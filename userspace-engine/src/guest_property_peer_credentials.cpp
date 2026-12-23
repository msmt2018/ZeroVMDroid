#include "zerodroid/userspace_engine/guest_property_peer_credentials.h"

#include <cerrno>
#include <cstring>
#include <string>
#include <utility>

#include <sys/socket.h>
#include <sys/types.h>

namespace zerodroid::userspace {

EngineResult<GuestPropertyPeerIdentity>
PosixGuestPropertyPeerCredentialProvider::read_peer_identity(
    const int accepted_socket_fd,
    const VmInstanceId instance_id) const {
    if (accepted_socket_fd < 0 || instance_id == 0U) {
        return EngineResult<GuestPropertyPeerIdentity>::failure(
            EngineErrorCode::InvalidArgument,
            "accepted Guest property socket and VM instance must be valid");
    }

#if defined(SO_PEERCRED)
    struct ucred credentials {};
    socklen_t credentials_size = static_cast<socklen_t>(sizeof(credentials));
    if (::getsockopt(
            accepted_socket_fd,
            SOL_SOCKET,
            SO_PEERCRED,
            &credentials,
            &credentials_size) != 0) {
        return EngineResult<GuestPropertyPeerIdentity>::failure(
            EngineErrorCode::PermissionDenied,
            std::string("cannot obtain authenticated Guest peer credentials: ") +
                std::strerror(errno));
    }
    if (credentials_size != static_cast<socklen_t>(sizeof(credentials)) ||
        credentials.pid <= 0) {
        return EngineResult<GuestPropertyPeerIdentity>::failure(
            EngineErrorCode::PermissionDenied,
            "kernel returned incomplete Guest peer credentials");
    }

    GuestPropertyPeerIdentity identity{};
    identity.instance_id = instance_id;
    identity.uid = static_cast<std::uint32_t>(credentials.uid);
    identity.gid = static_cast<std::uint32_t>(credentials.gid);
    identity.pid = static_cast<std::int32_t>(credentials.pid);
    return EngineResult<GuestPropertyPeerIdentity>::success(std::move(identity));
#else
    (void)accepted_socket_fd;
    return EngineResult<GuestPropertyPeerIdentity>::failure(
        EngineErrorCode::ServiceUnavailable,
        "SO_PEERCRED is unavailable on this platform");
#endif
}

}  // namespace zerodroid::userspace
