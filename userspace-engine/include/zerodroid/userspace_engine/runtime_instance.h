#pragma once

#include "zerodroid/userspace_engine/engine_types.h"
#include "zerodroid/userspace_engine/guest_fd_table.h"

#include <mutex>
#include <string>

namespace zerodroid::userspace {

struct RuntimeInstanceConfig final {
    VmInstanceId instance_id{0};
    std::string guest_root;
    std::string writable_data_directory;
    std::uint32_t guest_api_level{0};
    std::string guest_abi{"arm64-v8a"};
};

class RuntimeInstance final {
public:
    explicit RuntimeInstance(RuntimeInstanceConfig config);
    RuntimeInstance(const RuntimeInstance&) = delete;
    RuntimeInstance& operator=(const RuntimeInstance&) = delete;

    [[nodiscard]] EngineError prepare();
    [[nodiscard]] EngineError start();
    [[nodiscard]] EngineError pause();
    [[nodiscard]] EngineError resume();
    [[nodiscard]] EngineError stop() noexcept;
    [[nodiscard]] EngineError fail(std::string reason) noexcept;

    [[nodiscard]] RuntimeState state() const noexcept;
    [[nodiscard]] VmInstanceId instance_id() const noexcept;
    [[nodiscard]] const RuntimeInstanceConfig& config() const noexcept;
    [[nodiscard]] GuestFdTable& descriptors() noexcept;

private:
    RuntimeInstanceConfig config_;
    mutable std::mutex mutex_;
    RuntimeState state_{RuntimeState::Created};
    std::string failure_reason_;
    GuestFdTable descriptors_;
};

}  // namespace zerodroid::userspace
