#pragma once

#include "zerodroid/userspace_engine/guest_property_authorization_policy.h"
#include "zerodroid/userspace_engine/guest_property_contexts_loader.h"
#include "zerodroid/userspace_engine/guest_property_peer_credentials.h"
#include "zerodroid/userspace_engine/guest_property_service_listener.h"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace zerodroid::userspace {

struct GuestPropertyServiceRuntimeConfig final {
    VmInstanceId instance_id{0U};
    std::string socket_path;
    std::vector<GuestPropertyContextAccessRule> access_rules;
    GuestPropertyContextsLoaderOptions loader_options{};
    GuestPropertyServiceListenerOptions listener_options{};
    GuestPropertyProtocolLimits protocol_limits{};
};

// Owns the VM-scoped authorization policy, dispatcher and listener.
// The caller must invoke create() only after the Guest VFS is mounted and
// before exposing the property service endpoint. The reader is used only
// during create(); writer and credential provider must outlive this object.
class GuestPropertyServiceRuntime final {
public:
    [[nodiscard]] static EngineResult<std::unique_ptr<GuestPropertyServiceRuntime>> create(
        const GuestFileReader& guest_files,
        GuestPropertyWriter& writer,
        const GuestPropertyPeerCredentialProvider& credential_provider,
        GuestPropertyServiceRuntimeConfig config);

    ~GuestPropertyServiceRuntime();

    GuestPropertyServiceRuntime(const GuestPropertyServiceRuntime&) = delete;
    GuestPropertyServiceRuntime& operator=(const GuestPropertyServiceRuntime&) = delete;

    [[nodiscard]] EngineError start();
    void stop() noexcept;
    [[nodiscard]] bool is_running() const noexcept;
    [[nodiscard]] VmInstanceId instance_id() const noexcept;

private:
    GuestPropertyServiceRuntime(
        GuestPropertyServiceRuntimeConfig config,
        std::unique_ptr<GuestPropertyContextAuthorizationPolicy> authorization,
        GuestPropertyWriter& writer,
        const GuestPropertyPeerCredentialProvider& credential_provider);

    const VmInstanceId instance_id_;
    std::unique_ptr<GuestPropertyContextAuthorizationPolicy> authorization_;
    std::unique_ptr<GuestPropertyServiceDaemon> daemon_;
    std::unique_ptr<GuestPropertyServiceListener> listener_;
    mutable std::mutex mutex_;
    bool started_{false};
};

}  // namespace zerodroid::userspace
