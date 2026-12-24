#pragma once

#include "zerodroid/userspace_engine/engine_types.h"
#include "zerodroid/userspace_engine/guest_fd_table.h"
#include "zerodroid/userspace_engine/guest_property_service_runtime.h"

#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace zerodroid::userspace {

struct RuntimeInstanceConfig final {
    VmInstanceId instance_id{0};
    std::string guest_root;
    std::string writable_data_directory;
    std::uint32_t guest_api_level{0};
    std::string guest_abi{"arm64-v8a"};
    std::optional<GuestPropertyServiceRuntimeConfig> property_service;
};

// Dependencies are borrowed. guest_files is consumed synchronously by
// prepare(); writer and credential_provider must outlive RuntimeInstance.
struct RuntimeInstanceServices final {
    const GuestFileReader* guest_files{nullptr};
    GuestPropertyWriter* property_writer{nullptr};
    const GuestPropertyPeerCredentialProvider* credential_provider{nullptr};
};

class RuntimeInstance final {
public:
    explicit RuntimeInstance(
        RuntimeInstanceConfig config,
        RuntimeInstanceServices services = {});
    ~RuntimeInstance();

    RuntimeInstance(const RuntimeInstance&) = delete;
    RuntimeInstance& operator=(const RuntimeInstance&) = delete;

    [[nodiscard]] EngineError prepare();
    [[nodiscard]] EngineError start();
    [[nodiscard]] EngineError pause();
    [[nodiscard]] EngineError resume();
    [[nodiscard]] EngineError stop();
    [[nodiscard]] EngineError fail(std::string reason);

    [[nodiscard]] RuntimeState state() const noexcept;
    [[nodiscard]] VmInstanceId instance_id() const noexcept;
    [[nodiscard]] const RuntimeInstanceConfig& config() const noexcept;
    [[nodiscard]] GuestFdTable& descriptors() noexcept;

private:
    RuntimeInstanceConfig config_;
    RuntimeInstanceServices services_;
    mutable std::mutex mutex_;
    RuntimeState state_{RuntimeState::Created};
    std::string failure_reason_;
    GuestFdTable descriptors_;
    std::unique_ptr<GuestPropertyServiceRuntime> property_service_runtime_;
};

}  // namespace zerodroid::userspace
