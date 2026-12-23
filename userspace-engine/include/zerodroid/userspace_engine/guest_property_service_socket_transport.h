#pragma once

#include "zerodroid/userspace_engine/guest_property_service_client.h"

#include <chrono>
#include <string>

namespace zerodroid::userspace {

// Resolves a socket path inside the Host-visible mount of one Guest's
// namespace. Implementations must not return the Host Android property socket.
class GuestPropertySocketEndpointProvider {
public:
    virtual ~GuestPropertySocketEndpointProvider() = default;

    [[nodiscard]] virtual EngineResult<std::string> socket_path(
        VmInstanceId instance_id) const = 0;
};

struct GuestPropertySocketTransportOptions final {
    std::chrono::milliseconds connect_timeout{2000};
    std::chrono::milliseconds io_timeout{2000};
    std::size_t maximum_response_bytes{4U};
};

// POSIX AF_UNIX/SOCK_STREAM transport. A new connection is used for each
// property update, matching init's one-request-per-connection protocol.
class PosixGuestPropertySocketTransport final : public GuestPropertySocketTransport {
public:
    explicit PosixGuestPropertySocketTransport(
        const GuestPropertySocketEndpointProvider& endpoint_provider,
        GuestPropertySocketTransportOptions options = {});

    [[nodiscard]] EngineResult<std::vector<std::uint8_t>> transact(
        VmInstanceId instance_id,
        const std::vector<std::uint8_t>& request,
        bool response_expected) override;

    void close(VmInstanceId instance_id) noexcept override;

private:
    const GuestPropertySocketEndpointProvider& endpoint_provider_;
    const GuestPropertySocketTransportOptions options_;
};

}  // namespace zerodroid::userspace
