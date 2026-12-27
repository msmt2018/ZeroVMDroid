#pragma once

#include "zerodroid/userspace_engine/guest_property_service_daemon.h"

#include <cstdint>
#include <string>

namespace zerodroid::userspace {

// Reads identity from the accepted Guest property-service socket itself.
// The supplied VM instance is routing metadata owned by the acceptor; it is
// never inferred from peer-controlled request bytes.
class GuestPropertyPeerCredentialProvider {
public:
    virtual ~GuestPropertyPeerCredentialProvider() = default;

    [[nodiscard]] virtual EngineResult<GuestPropertyPeerIdentity> read_peer_identity(
        int accepted_socket_fd,
        VmInstanceId instance_id) const = 0;
};

// Resolves the Guest SELinux domain from the VM's own process/security model.
// Implementations must not return the Host process label as a Guest label.
class GuestPropertyPeerSecurityContextResolver {
public:
    virtual ~GuestPropertyPeerSecurityContextResolver() = default;

    [[nodiscard]] virtual EngineResult<std::string> resolve_guest_security_context(
        VmInstanceId instance_id,
        std::int32_t host_pid,
        std::uint32_t host_uid,
        std::uint32_t host_gid) const = 0;
};

// Linux/Android Unix-domain socket credentials. SO_PEERCRED supplies kernel
// authenticated Host PID/UID/GID. Guest SELinux identity is optional and must
// come from the injected Guest process/security model, never SO_PEERSEC.
class PosixGuestPropertyPeerCredentialProvider final
    : public GuestPropertyPeerCredentialProvider {
public:
    explicit PosixGuestPropertyPeerCredentialProvider(
        const GuestPropertyPeerSecurityContextResolver* guest_context_resolver = nullptr);
    [[nodiscard]] EngineResult<GuestPropertyPeerIdentity> read_peer_identity(
        int accepted_socket_fd,
        VmInstanceId instance_id) const override;

private:
    const GuestPropertyPeerSecurityContextResolver* guest_context_resolver_;
};

}  // namespace zerodroid::userspace
