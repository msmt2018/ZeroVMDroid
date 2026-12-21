#include "zerodroid/userspace_engine/guest_process.h"

#include <elf.h>
#include <memory>
#include <utility>

namespace zerodroid::userspace {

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
    const GuestSymbolResolver& resolver) {
    if (config_.process_id == 0U) {
        return {EngineErrorCode::InvalidArgument, "Guest process ID must be non-zero"};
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
        exit_code_.reset();
    }

    auto loaded = elf_loader_.load(executable, address_space);
    if (!loaded.ok()) {
        return fail_exec(previous_state, loaded.error);
    }
    if (!loaded.value.interpreter.empty()) {
        return fail_exec(
            previous_state,
            {EngineErrorCode::InvalidState,
             "PT_INTERP execution is gated until interpreter loading is implemented"});
    }

    const EngineError relocation_error = linker_.relocate(loaded.value, resolver);
    if (!relocation_error.ok()) {
        return fail_exec(previous_state, relocation_error);
    }

    const std::vector<GuestAuxiliaryEntry> auxiliary_entries{
        {AT_PHDR, static_cast<std::uint64_t>(loaded.value.program_header_address)},
        {AT_PHENT, loaded.value.program_header_entry_size},
        {AT_PHNUM, loaded.value.program_header_count},
        {AT_PAGESZ, GuestAddressSpace::page_size()},
        {AT_ENTRY, static_cast<std::uint64_t>(loaded.value.entry_point)},
        {AT_NULL, 0U}
    };
    auto stack = stack_builder_.build(
        address_space, arguments, environment, auxiliary_entries);
    if (!stack.ok()) {
        return fail_exec(previous_state, stack.error);
    }

    auto candidate = std::make_unique<Image>();
    candidate->executable = std::move(loaded.value);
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
        result.entry_point = image_->executable.entry_point;
        result.stack_pointer = image_->initial_stack.stack_pointer;
    }
    return result;
}

}  // namespace zerodroid::userspace
