#pragma once

#include "zerodroid/userspace_engine/engine_types.h"
#include "zerodroid/userspace_engine/guest_initial_stack.h"
#include "zerodroid/userspace_engine/guest_file_reader.h"
#include "zerodroid/userspace_engine/guest_object_graph.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace zerodroid::userspace {

enum class GuestProcessState : std::uint8_t {
    New,
    Loading,
    Ready,
    Running,
    Exited,
    Failed
};

struct GuestProcessConfig final {
    std::uint64_t process_id{0U};
    GuestElfLoadOptions elf_options{};
    GuestInitialStackOptions stack_options{};
    std::size_t maximum_interpreter_size{256U * 1024U * 1024U};
    GuestObjectGraphOptions object_graph_options{};
    GuestLinkerOptions linker_options{};
};

struct GuestProcessSnapshot final {
    std::uint64_t process_id{0U};
    GuestProcessState state{GuestProcessState::New};
    std::uintptr_t entry_point{0U};
    std::uintptr_t stack_pointer{0U};
    std::optional<std::int32_t> exit_code;
    std::string last_error;
};

class GuestProcess final {
public:
    explicit GuestProcess(GuestProcessConfig config);
    GuestProcess(const GuestProcess&) = delete;
    GuestProcess& operator=(const GuestProcess&) = delete;

    [[nodiscard]] EngineError exec(
        const std::vector<std::uint8_t>& executable,
        const GuestAddressSpace& address_space,
        const std::vector<std::string>& arguments,
        const std::vector<std::string>& environment,
        const GuestSymbolResolver& resolver = {},
        const GuestFileReader* file_reader = nullptr);

    [[nodiscard]] EngineError start();
    [[nodiscard]] EngineError mark_exited(std::int32_t exit_code);
    [[nodiscard]] GuestProcessSnapshot snapshot() const;

private:
    struct Image final {
        GuestObjectGraph executable_graph;
        std::optional<GuestObjectGraph> interpreter_graph;
        GuestInitialStack initial_stack;
    };

    GuestProcessConfig config_;
    GuestElfLoader elf_loader_;
    GuestLinker linker_;
    GuestObjectGraphLoader object_graph_loader_;
    GuestInitialStackBuilder stack_builder_;
    mutable std::mutex state_mutex_;
    std::mutex exec_mutex_;
    GuestProcessState state_{GuestProcessState::New};
    std::unique_ptr<Image> image_;
    std::optional<std::int32_t> exit_code_;
    std::string last_error_;

    [[nodiscard]] EngineError fail_exec(
        GuestProcessState previous_state,
        EngineError error);
};

}  // namespace zerodroid::userspace
