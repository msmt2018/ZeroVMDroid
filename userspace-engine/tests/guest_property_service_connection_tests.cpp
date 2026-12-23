#include "zerodroid/userspace_engine/guest_property_service_connection.h"

#include "zerodroid/userspace_engine/guest_property_area.h"

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #condition); std::abort(); } } while (false)

using namespace zerodroid::userspace;

class FixedCredentials final : public GuestPropertyPeerCredentialProvider {
public:
    explicit FixedCredentials(GuestPropertyPeerIdentity identity) : identity_(std::move(identity)) {}

    EngineResult<GuestPropertyPeerIdentity> read_peer_identity(
        int,
        VmInstanceId) const override {
        return EngineResult<GuestPropertyPeerIdentity>::success(identity_);
    }

private:
    GuestPropertyPeerIdentity identity_;
};

class AllowTestProperties final : public GuestPropertyAuthorizationPolicy {
public:
    EngineResult<bool> authorize_set(
        const GuestPropertyPeerIdentity& peer,
        const std::string& name,
        const std::string&) const override {
        return EngineResult<bool>::success(
            peer.uid == 1000U && name.compare(0U, 5U, "test.") == 0);
    }
};

GuestPropertyPeerIdentity make_peer() {
    GuestPropertyPeerIdentity peer{};
    peer.instance_id = 42U;
    peer.uid = 1000U;
    peer.gid = 1000U;
    peer.pid = 123;
    return peer;
}

void write_all(int fd, const std::vector<std::uint8_t>& bytes) {
    std::size_t offset = 0U;
    while (offset < bytes.size()) {
        const ssize_t count = ::send(
            fd, bytes.data() + offset, bytes.size() - offset, MSG_NOSIGNAL);
        CHECK(count > 0);
        offset += static_cast<std::size_t>(count);
    }
}

std::vector<std::uint8_t> make_request(
    GuestPropertyProtocolVersion version,
    const std::string& name,
    const std::string& value) {
    const auto result = GuestPropertyServiceProtocol::encode_set_request(
        version, GuestPropertySetRequest{name, value});
    CHECK(result.ok());
    return result.value;
}

void test_v2_authorized_dispatch() {
    int sockets[2]{-1, -1};
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    AllowTestProperties policy;
    GuestPropertyServiceDaemon daemon(42U, policy, writer);
    FixedCredentials credentials(make_peer());
    GuestPropertyServiceConnection connection(sockets[0], 42U, credentials, daemon);
    const auto request = make_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2, "test.connection", "active");
    std::thread peer([&]() { write_all(sockets[1], request); });
    const auto result = connection.handle();
    CHECK(result.ok());
    CHECK(result.value.dispatch.accepted);
    CHECK(result.value.close_connection);
    std::array<std::uint8_t, 4U> response{};
    CHECK(::recv(sockets[1], response.data(), response.size(), MSG_WAITALL) == 4);
    CHECK(response[0] == 0U && response[1] == 0U &&
          response[2] == 0U && response[3] == 0U);
    const auto stored = area.read_property("test.connection", 92U);
    CHECK(stored.ok() && stored.value == "active");
    peer.join();
    ::close(sockets[0]);
    ::close(sockets[1]);
}

void test_v1_dispatch_closes_without_payload() {
    int sockets[2]{-1, -1};
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    DenyAllGuestPropertyAuthorizationPolicy policy;
    GuestPropertyServiceDaemon daemon(42U, policy, writer);
    FixedCredentials credentials(make_peer());
    GuestPropertyServiceConnection connection(sockets[0], 42U, credentials, daemon);
    const auto request = make_request(
        GuestPropertyProtocolVersion::LegacyV1, "test.legacy", "value");
    write_all(sockets[1], request);
    const auto result = connection.handle();
    CHECK(result.ok());
    CHECK(!result.value.dispatch.accepted);
    CHECK(result.value.dispatch.response.empty());
    CHECK(result.value.close_connection);
    ::close(sockets[0]);
    std::uint8_t byte = 0U;
    CHECK(::recv(sockets[1], &byte, 1U, 0) == 0);
    ::close(sockets[1]);
}

void test_truncated_frame_is_rejected() {
    int sockets[2]{-1, -1};
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    DenyAllGuestPropertyAuthorizationPolicy policy;
    GuestPropertyServiceDaemon daemon(42U, policy, writer);
    FixedCredentials credentials(make_peer());
    GuestPropertyServiceConnection connection(sockets[0], 42U, credentials, daemon);
    const std::array<std::uint8_t, 4U> command{1U, 0U, 0U, 0U};
    CHECK(::send(sockets[1], command.data(), command.size(), MSG_NOSIGNAL) == 4);
    ::shutdown(sockets[1], SHUT_WR);
    const auto result = connection.handle();
    CHECK(!result.ok());
    CHECK(result.error.code == EngineErrorCode::TransportFailed);
    ::close(sockets[0]);
    ::close(sockets[1]);
}

void test_mismatched_vm_identity_is_rejected() {
    int sockets[2]{-1, -1};
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    DenyAllGuestPropertyAuthorizationPolicy policy;
    GuestPropertyServiceDaemon daemon(42U, policy, writer);
    auto peer = make_peer();
    peer.instance_id = 43U;
    FixedCredentials credentials(peer);
    GuestPropertyServiceConnection connection(sockets[0], 42U, credentials, daemon);
    const auto result = connection.handle();
    CHECK(!result.ok());
    CHECK(result.error.code == EngineErrorCode::PermissionDenied);
    ::close(sockets[0]);
    ::close(sockets[1]);
}

void test_invalid_v2_length_is_rejected_before_body_read() {
    int sockets[2]{-1, -1};
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    DenyAllGuestPropertyAuthorizationPolicy policy;
    GuestPropertyServiceDaemon daemon(42U, policy, writer);
    FixedCredentials credentials(make_peer());
    GuestPropertyServiceConnection connection(sockets[0], 42U, credentials, daemon);
    const std::array<std::uint8_t, 8U> prefix{
        1U, 0U, 2U, 0U, 0xffU, 0xffU, 0xffU, 0x7fU};
    CHECK(::send(sockets[1], prefix.data(), prefix.size(), MSG_NOSIGNAL) == 8);
    const auto result = connection.handle();
    CHECK(!result.ok());
    CHECK(result.error.code == EngineErrorCode::InvalidArgument);
    ::close(sockets[0]);
    ::close(sockets[1]);
}

}  // namespace

int main() {
    test_v2_authorized_dispatch();
    test_v1_dispatch_closes_without_payload();
    test_truncated_frame_is_rejected();
    test_mismatched_vm_identity_is_rejected();
    test_invalid_v2_length_is_rejected_before_body_read();
    return 0;
}
