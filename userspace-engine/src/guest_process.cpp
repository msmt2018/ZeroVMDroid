#include "zerodroid/userspace_engine/guest_process.h"

#include <elf.h>
#include <memory>
#include <utility>

namespace zerodroid::userspace {
namespace {

bool valid_interpreter_path(const std::string& path) {
    if (path.empty() || path.front() != '/' || path.size() > 4096U ||
        path.find('\\0') != std::string::npos) {
        return false;
    }

    std::size_t component_begin = 1U;
    while (component_begin <= path.size()) {
        const std::size_t separator = path.find('/', component_begin);
        const std::size_t component_end = separator == std::string::npos
            ? path.size()
            : separator;
        const std::string component =
            path.substr(component_begin, component_end - component_begin);
        if (component == "..") {
            return false;
        }
        if (separator == std::string::npos) {
            break;
        }
        component_begin = separator + 1U;
    }
    return true;
}

EngineError reject_unresolved_dependencies(
    const GuestElfDynamicInfo& dynamic_info,
    const char* object_name) {
    if (!dynamic_info.dependencies.empty()) {
        return {
            EngineErrorCode::InvalidState,
            std::string(object_name) +
                " has DT_NEEDED dependencies; recursive Guest object loading is not implemented"
        };
    }
    return EngineError::success();
}

}  // namespace

GuestProcess::GuestProcess(GuestProcessConfig config)
    : config_(std::move(config)),
      elf_loader_(config_.elf_options),
      stack_builder_(config_.stack_options) {}

EngineError GuestProcess::fail_exec(
    GuestProcessState previous_state,
    EngineError error) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    state_ = previous_state == GuestProcessState::New
        ? GuestProcessState::Failed
        : previous_state;
    last_error_ = error.message;
    return error;
}

EngineError GuestProcess::exec(
    const std::vector<std::uint8_t>& executable,
    const GuestAddressSpace& address_space,
    const std::vector<std::string>& arguments,
    const std::vector<std::string>& environment,
    const GuestSymbolResolver& resolver,
    const GuestFileReader* file_reader) {
    if (config_.process_id == 0U || config_.maximum_interpreter_size == 0U) {
        return {EngineErrorCode::InvalidArgument,
                "Guest process ID and interpreter size limit must be non-zero"};
    }
    std::lock_guard<std::mutex> operation_lock(exec_mutex_);

    GuestProcessState previous_state;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (state_ == GuestProcessState::Running || state_ == GuestProcessState::Loading) {
            return {EngineErrorCode::InvalidState,
                    "exec is not permitted while the Guest process is active"};
        }
        previous_state = state_;
        state_ = GuestProcessState::Loading;
        last_error_.clear();
    }

    auto loaded = elf_loader_.load(executable, address_space);
    if (!loaded.ok()) {
        return fail_exec(previous_state, loaded.error);
    }

    std::optional<LoadedGuestElf> loaded_interpreter;
    if (!loaded.value.interpreter.empty()) {
        if (file_reader == nullptr) {
            return fail_exec(
                previous_state,
                {EngineErrorCode::InvalidState,
                 "PT_INTERP requires a bounded GuestFileReader"});
        }
        if (!valid_interpreter_path(loaded.value.interpreter)) {
            return fail_exec(
                previous_state,
                {EngineErrorCode::InvalidArgument,
                 "PT_INTERP path must be absolute and cannot traverse parent directories"});
        }

        auto interpreter_bytes = file_reader->read_file(
            loaded.value.interpreter, config_.maximum_interpreter_size);
        if (!interpreter_bytes.ok()) {
            return fail_exec(previous_state, interpreter_bytes.error);
        }
        if (interpreter_bytes.value.empty() ||
            interpreter_bytes.value.size() > config_.maximum_interpreter_size) {
            return fail_exec(
                previous_state,
                {EngineErrorCode::InvalidArgument,
                 "Guest interpreter image is empty or exceeds configured size limit"});
        }

        auto interpreter = elf_loader_.load(interpreter_bytes.value, address_space);
        if (!interpreter.ok()) {
            return fail_exec(previous_state, interpreter.error);
        }
        if (!interpreter.value.interpreter.empty()) {
            return fail_exec(
                previous_state,
                {EngineErrorCode::InvalidArgument,
                 "nested PT_INTERP is rejected"});
        }

        auto interpreter_dynamic = linker_.inspect(interpreter.value);
        if (!interpreter_dynamic.ok()) {
            return fail_exec(previous_state, interpreter_dynamic.error);
        }
        const EngineError interpreter_dependencies =
            reject_unresolved_dependencies(interpreter_dynamic.value, "Guest interpreter");
        if (!interpreter_dependencies.ok()) {
            return fail_exec(previous_state, interpreter_dependencies);
        }

        const EngineError interpreter_relocation =
            linker_.relocate(interpreter.value, resolver);
        if (!interpreter_relocation.ok()) {
            return fail_exec(previous_state, interpreter_relocation);
        }
        loaded_interpreter.emplace(std::move(interpreter.value));
    }

    auto executable_dynamic = linker_.inspect(loaded.value);
    if (!executable_dynamic.ok()) {
        return fail_exec(previous_state, executable_dynamic.error);
    }
    const EngineError executable_dependencies =
        reject_unresolved_dependencies(executable_dynamic.value, "Guest executable");
    if (!executable_dependencies.ok()) {
        return fail_exec(previous_state, executable_dependencies);
    }

    const EngineError relocation_error = linker_.relocate(loaded.value, resolver);
    if (!relocation_error.ok()) {
        return fail_exec(previous_state, relocation_error);
    }

    const std::uint64_t interpreter_base = loaded_interpreter.has_value()
        ? static_cast<std::uint64_t>(loaded_interpreter->load_bias)
        : 0U;
    const std::vector<GuestAuxiliaryEntry> auxiliary_entries{
        {AT_PHDR, static_cast<std::uint64_t>(loaded.value.program_header_address)},
        {AT_PHENT, loaded.value.program_header_entry_size},
        {AT_PHNUM, loaded.value.program_header_count},
        {AT_PAGESZ, GuestAddressSpace::page_size()},
        {AT_BASE, interpreter_base},
        {AT_ENTRY, static_cast<std::uint64_t>(loaded.value.entry_point)}
    };
    auto stack = stack_builder_.build(
        address_space, arguments, environment, auxiliary_entries);
    if (!stack.ok()) {
        return fail_exec(previous_state, stack.error);
    }

    auto candidate = std::make_unique<Image>();
    candidate->executable = std::move(loaded.value);
    candidate->interpreter = std::move(loaded_interpreter);
    candidate->initial_stack = std::move(stack.value);

    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        image_ = std::move(candidate);
        state_ = GuestProcessState::Ready;
        exit_code_.reset();
        last_error_.clear();
    }
    return EngineError::success();
}

EngineError GuestProcess::start() {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (state_ != GuestProcessState::Ready) {
        return {EngineErrorCode::InvalidState, "start requires Ready state"};
    }
    return {
        EngineErrorCode::InvalidState,
        "Guest instruction execution is disabled until the syscall and signal boundary is qualified"
    };
}

EngineError GuestProcess::mark_exited(std::int32_t exit_code) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (state_ == GuestProcessState::Exited) {
        return EngineError::success();
    }
    if (state_ != GuestProcessState::Running) {
        return {EngineErrorCode::InvalidState, "exit notification requires Running state"};
    }
    state_ = GuestProcessState::Exited;
    exit_code_ = exit_code;
    return EngineError::success();
}

GuestProcessSnapshot GuestProcess::snapshot() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    GuestProcessSnapshot result{};
    result.process_id = config_.process_id;
    result.state = state_;
    result.exit_code = exit_code_;
    result.last_error = last_error_;
    if (image_) {
        result.entry_point = image_->interpreter.has_value()
            ? image_->interpreter->entry_point
            : image_->executable.entry_point;
        result.stack_pointer = image_->initial_stack.stack_pointer;
    }
    return result;
}

}  // namespace zerodroid::userspace
