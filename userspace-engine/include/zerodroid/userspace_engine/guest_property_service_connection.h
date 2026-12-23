#pragma once

#include "zerodroid/userspace_engine/guest_property_peer_credentials.h"

#include <chrono>
#include <cstddef>
#include <cstdint>

namespace zerodroid::userspace {

struct GuestPropertyServiceConnectionOptions final {
    std::chrono::milliseconds io_timeout{2000};
    std::size_t maximum_message_bytes{8192U};
    GuestPropertyProtocolLimits protocol_limits{};
};

struct GuestPropertyServiceConnectionResult final {
    GuestPropertyServiceDispatchResult dispatch{};
    bool close_connection{true};
};

// Handles exactly one request on an already accepted AF_UNIX/SOCK_STREAM
// descriptor. The descriptor is borrowed: this class never closes it.
// The acceptor owns VM routing metadata and must close the connection after
// handle() returns. Peer identity is read from kernel socket credentials.
class GuestPropertyServiceConnection final {
public:
    GuestPropertyServiceConnection(
        int accepted_socket_fd,
        VmInstanceId instance_id,
        const GuestPropertyPeerCredentialProvider& credential_provider,
        GuestPropertyServiceDaemon& daemon,
        GuestPropertyServiceConnectionOptions options = {});

    [[nodiscard]] EngineResult<GuestPropertyServiceConnectionResult> handle() const;

private:
    const int accepted_socket_fd_;
    const VmInstanceId instance_id_;
    const GuestPropertyPeerCredentialProvider& credential_provider_;
    GuestPropertyServiceDaemon& daemon_;
    const GuestPropertyServiceConnectionOptions options_;
};

}  // namespace zerodroid::userspace
