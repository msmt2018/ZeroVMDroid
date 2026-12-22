#include "zerodroid/userspace_engine/guest_process.h"

#include <elf.h>
#include <memory>
#include <utility>

namespace zerodroid::userspace {
namespace {

bool valid_guest_object_path(const std::string& path) {
    if (path.empty() || path.front() != '/' || path.size() > 4096U ||
        path.find('\0') != std::string::npos) {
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
        if (component == "." || component == "..") {
            return false;
        }
        if (separator == std::string::npos) {
            break;
        }
        component_begin = separator + 1U;
    }
    return true;
}

std::string executable_guest_path(const std::vector<std::string>& arguments) {
    if (!arguments.empty() && valid_guest_object_path(arguments.front())) {
        return arguments.front();
    }
    return "/system/bin/guest-executable";
}

EngineResult<GuestObjectGraph> make_single_object_graph(
    const std::string& path,
    const std::vector<std::uint8_t>& bytes,
    LoadedGuestElf image,
    GuestElfDynamicInfo dynamic_info) {
    GuestObjectGraph graph{};
    graph.objects.push_back(GuestLoadedObject{
        path, std::move(image), std::move(dynamic_info), {}, "default", {0U}
    });
    graph.root_index = 0U;
    graph.total_file_bytes = bytes.size();
    return EngineResult<GuestObjectGraph>::success(std::move(graph));
}

}  // namespace

GuestProcess::GuestProcess(GuestProcessConfig config)
    : config_(std::move(config)),
      elf_loader_(config_.elf_options),
      linker_(config_.linker_options),
      object_graph_loader_(
          config_.object_graph_options,
          config_.elf_options,
          config_.linker_options),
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

    auto initial_executable = elf_loader_.load(executable, address_space);
    if (!initial_executable.ok()) {
        return fail_exec(previous_state, initial_executable.error);
    }

    std::optional<GuestObjectGraph> interpreter_graph;
    std::uint64_t interpreter_base = 0U;
    if (!initial_executable.value.interpreter.empty()) {
        if (file_reader == nullptr) {
            return fail_exec(
                previous_state,
                {EngineErrorCode::InvalidState,
                 "PT_INTERP requires a bounded GuestFileReader"});
        }
        if (!valid_guest_object_path(initial_executable.value.interpreter)) {
            return fail_exec(
                previous_state,
                {EngineErrorCode::InvalidArgument,
                 "PT_INTERP path must be absolute and traversal-free"});
        }

        auto interpreter_bytes = file_reader->read_file(
            initial_executable.value.interpreter,
            config_.maximum_interpreter_size);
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

        auto loaded_interpreter = elf_loader_.load(interpreter_bytes.value, address_space);
        if (!loaded_interpreter.ok()) {
            return fail_exec(previous_state, loaded_interpreter.error);
        }
        if (!loaded_interpreter.value.interpreter.empty()) {
            return fail_exec(
                previous_state,
                {EngineErrorCode::InvalidArgument, "nested PT_INTERP is rejected"});
        }

        auto graph = object_graph_loader_.load(
            initial_executable.value.interpreter,
            interpreter_bytes.value,
            address_space,
            *file_reader);
        if (!graph.ok()) {
            return fail_exec(previous_state, graph.error);
        }
        for (std::size_t index = 0U; index < graph.value.objects.size(); ++index) {
            if (index != graph.value.root_index &&
                !graph.value.objects[index].image.interpreter.empty()) {
                return fail_exec(
                    previous_state,
                    {EngineErrorCode::InvalidArgument,
                     "PT_INTERP in an interpreter dependency object is rejected"});
            }
        }
        const LoadedGuestElf& root =
            graph.value.objects[graph.value.root_index].image;
        interpreter_base = static_cast<std::uint64_t>(root.load_bias);
        interpreter_graph.emplace(std::move(graph.value));
    }

    EngineResult<GuestObjectGraph> executable_graph =
        EngineResult<GuestObjectGraph>::failure(
            EngineErrorCode::InternalError, "Guest executable graph was not initialized");
    if (file_reader != nullptr) {
        executable_graph = object_graph_loader_.load(
            executable_guest_path(arguments),
            executable,
            address_space,
            *file_reader);
    } else {
        auto dynamic = linker_.inspect(initial_executable.value);
        if (!dynamic.ok()) {
            return fail_exec(previous_state, dynamic.error);
        }
        if (!dynamic.value.dependencies.empty()) {
            return fail_exec(
                previous_state,
                {EngineErrorCode::InvalidState,
                 "DT_NEEDED requires a bounded GuestFileReader"});
        }
        executable_graph = make_single_object_graph(
            executable_guest_path(arguments),
            executable,
            std::move(initial_executable.value),
            std::move(dynamic.value));
    }
    if (!executable_graph.ok()) {
        return fail_exec(previous_state, executable_graph.error);
    }

    for (std::size_t index = 0U;
         index < executable_graph.value.objects.size();
         ++index) {
        GuestLoadedObject& object = executable_graph.value.objects[index];
        if (index != executable_graph.value.root_index &&
            !object.image.interpreter.empty()) {
            return fail_exec(
                previous_state,
                {EngineErrorCode::InvalidArgument,
                 "PT_INTERP is only valid on the executable root object"});
        }
        if (index == executable_graph.value.root_index &&
            !object.image.interpreter.empty() &&
            !interpreter_graph.has_value()) {
            return fail_exec(
                previous_state,
                {EngineErrorCode::InvalidState,
                 "executable PT_INTERP was not loaded into the candidate image"});
        }
    }

    const auto make_scope = [](const GuestObjectGraph& graph, std::size_t requester) {
        std::vector<const GuestLoadedObject*> scope;
        if (requester >= graph.objects.size()) {
            return scope;
        }
        const std::vector<std::size_t>& indices =
            graph.objects[requester].visible_object_indices;
        scope.reserve(indices.size());
        for (const std::size_t index : indices) {
            if (index < graph.objects.size()) {
                scope.push_back(&graph.objects[index]);
            }
        }
        if (scope.empty() && graph.root_index < graph.objects.size()) {
            scope.push_back(&graph.objects[graph.root_index]);
        }
        return scope;
    };
    const auto make_graph_resolver = [this, &resolver](
        std::vector<const GuestLoadedObject*> primary_scope,
        std::vector<const GuestLoadedObject*> secondary_scope) {
        return GuestSymbolResolver(
            [this, primary_scope = std::move(primary_scope),
             secondary_scope = std::move(secondary_scope), &resolver](
                const std::string& symbol_name,
                std::uint8_t binding,
                std::uint8_t type,
                const std::string& version,
                std::uint32_t version_hash,
                bool weak_version) -> EngineResult<GuestResolvedSymbol> {
                static_cast<void>(weak_version);
                auto resolved = linker_.resolve_symbol(
                    primary_scope, symbol_name, binding, type, version, version_hash);
                if (resolved.ok() || resolved.error.code != EngineErrorCode::InvalidState) {
                    return resolved;
                }
                if (!secondary_scope.empty()) {
                    resolved = linker_.resolve_symbol(
                        secondary_scope, symbol_name, binding, type, version, version_hash);
                    if (resolved.ok() || resolved.error.code != EngineErrorCode::InvalidState) {
                        return resolved;
                    }
                }
                if (resolver) {
                    return resolver(
                        symbol_name, binding, type, version, version_hash, weak_version);
                }
                return resolved;
            });
    };
    const std::vector<const GuestLoadedObject*> executable_root_scope =
        make_scope(executable_graph.value, executable_graph.value.root_index);
    const std::vector<const GuestLoadedObject*> interpreter_root_scope =
        interpreter_graph.has_value()
            ? make_scope(*interpreter_graph, interpreter_graph->root_index)
            : std::vector<const GuestLoadedObject*>{};

    if (interpreter_graph.has_value()) {
        for (std::size_t index = 0U; index < interpreter_graph->objects.size(); ++index) {
            GuestLoadedObject& object = interpreter_graph->objects[index];
            GuestSymbolResolver object_resolver = make_graph_resolver(
                make_scope(*interpreter_graph, index), executable_root_scope);
            const EngineError relocation = linker_.relocate(object.image, object_resolver);
            if (!relocation.ok()) {
                return fail_exec(previous_state, relocation);
            }
        }
    }
    for (std::size_t index = 0U; index < executable_graph.value.objects.size(); ++index) {
        GuestLoadedObject& object = executable_graph.value.objects[index];
        GuestSymbolResolver object_resolver = make_graph_resolver(
            make_scope(executable_graph.value, index), interpreter_root_scope);
        const EngineError relocation = linker_.relocate(object.image, object_resolver);
        if (!relocation.ok()) {
            return fail_exec(previous_state, relocation);
        }
    }

    const LoadedGuestElf& executable_root =
        executable_graph.value.objects[executable_graph.value.root_index].image;
    const std::vector<GuestAuxiliaryEntry> auxiliary_entries{
        {AT_PHDR, static_cast<std::uint64_t>(executable_root.program_header_address)},
        {AT_PHENT, executable_root.program_header_entry_size},
        {AT_PHNUM, executable_root.program_header_count},
        {AT_PAGESZ, GuestAddressSpace::page_size()},
        {AT_BASE, interpreter_base},
        {AT_ENTRY, static_cast<std::uint64_t>(executable_root.entry_point)}
    };
    auto stack = stack_builder_.build(
        address_space, arguments, environment, auxiliary_entries);
    if (!stack.ok()) {
        return fail_exec(previous_state, stack.error);
    }

    auto candidate = std::make_unique<Image>();
    candidate->executable_graph = std::move(executable_graph.value);
    candidate->interpreter_graph = std::move(interpreter_graph);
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
    if (image_ && !image_->executable_graph.objects.empty()) {
        const LoadedGuestElf& executable =
            image_->executable_graph.objects[image_->executable_graph.root_index].image;
        result.entry_point = image_->interpreter_graph.has_value()
            ? image_->interpreter_graph->objects[
                  image_->interpreter_graph->root_index].image.entry_point
            : executable.entry_point;
        result.stack_pointer = image_->initial_stack.stack_pointer;
    }
    return result;
}

}  // namespace zerodroid::userspace
