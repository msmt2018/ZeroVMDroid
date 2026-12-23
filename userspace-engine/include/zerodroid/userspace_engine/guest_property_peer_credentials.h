#pragma once

#include "zerodroid/userspace_engine/guest_property_service_daemon.h"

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

// Linux/Android Unix-domain socket credentials. SO_PEERCRED supplies kernel
// authenticated PID/UID/GID. It does not provide a SELinux security context.
class PosixGuestPropertyPeerCredentialProvider final
    : public GuestPropertyPeerCredentialProvider {
public:
    [[nodiscard]] EngineResult<GuestPropertyPeerIdentity> read_peer_identity(
        int accepted_socket_fd,
        VmInstanceId instance_id) const override;
};

}  // namespace zerodroid::userspace
