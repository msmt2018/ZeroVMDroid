#include "zerodroid/userspace_engine/guest_property_peer_credentials.h"

#include <cerrno>
#include <cstring>
#include <string>
#include <utility>

#include <sys/socket.h>
#include <sys/types.h>

namespace zerodroid::userspace {
namespace {

bool valid_guest_security_context(const std::string& context) noexcept {
    if (context.empty() || context.size() > 256U) {
        return false;
    }
    for (const char raw_character : context) {
        const auto character = static_cast<unsigned char>(raw_character);
        if (character < 0x21U || character > 0x7eU) {
            return false;
        }
    }
    return true;
}

}  // namespace

PosixGuestPropertyPeerCredentialProvider::PosixGuestPropertyPeerCredentialProvider(
    const GuestPropertyPeerSecurityContextResolver* guest_context_resolver)
    : guest_context_resolver_(guest_context_resolver) {}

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
    if (guest_context_resolver_ != nullptr) {
        auto guest_context = guest_context_resolver_->resolve_guest_security_context(
            instance_id, identity.pid, identity.uid, identity.gid);
        if (!guest_context.ok()) {
            return EngineResult<GuestPropertyPeerIdentity>::failure(
                guest_context.error.code, guest_context.error.message);
        }
        if (!valid_guest_security_context(guest_context.value)) {
            return EngineResult<GuestPropertyPeerIdentity>::failure(
                EngineErrorCode::PermissionDenied,
                "Guest security-context resolver returned an invalid label");
        }
        identity.security_context = std::move(guest_context.value);
    }
    return EngineResult<GuestPropertyPeerIdentity>::success(std::move(identity));
#else
    (void)accepted_socket_fd;
    return EngineResult<GuestPropertyPeerIdentity>::failure(
        EngineErrorCode::ServiceUnavailable,
        "SO_PEERCRED is unavailable on this platform");
#endif
}

}  // namespace zerodroid::userspace
