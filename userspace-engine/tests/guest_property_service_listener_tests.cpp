#include "zerodroid/userspace_engine/guest_property_service_listener.h"

#include "zerodroid/userspace_engine/guest_property_area.h"

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #condition); std::abort(); } } while (false)

using namespace zerodroid::userspace;

class CurrentUidPolicy final : public GuestPropertyAuthorizationPolicy {
public:
    EngineResult<bool> authorize_set(
        const GuestPropertyPeerIdentity& peer,
        const std::string& name,
        const std::string&) const override {
        return EngineResult<bool>::success(
            peer.uid == static_cast<std::uint32_t>(::getuid()) &&
            name.compare(0U, 5U, "test.") == 0);
    }
};

std::string make_socket_path() {
    char path[] = "/tmp/zerodroid-property-listener-XXXXXX";
    const int fd = ::mkstemp(path);
    CHECK(fd >= 0);
    CHECK(::close(fd) == 0);
    CHECK(::unlink(path) == 0);
    return std::string(path) + ".sock";
}

std::vector<std::uint8_t> make_request() {
    const auto encoded = GuestPropertyServiceProtocol::encode_set_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2,
        GuestPropertySetRequest{"test.listener", "ready"});
    CHECK(encoded.ok());
    return encoded.value;
}

void send_all(int fd, const std::vector<std::uint8_t>& bytes) {
    std::size_t offset = 0U;
    while (offset < bytes.size()) {
        const ssize_t count = ::send(
            fd, bytes.data() + offset, bytes.size() - offset, MSG_NOSIGNAL);
        CHECK(count > 0);
        offset += static_cast<std::size_t>(count);
    }
}

void test_listener_serves_guest_property_request_and_cleans_socket() {
    const std::string path = make_socket_path();
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    CurrentUidPolicy policy;
    GuestPropertyServiceDaemon daemon(77U, policy, writer);
    PosixGuestPropertyPeerCredentialProvider credentials;
    GuestPropertyServiceListenerOptions options{};
    options.worker_count = 2U;
    options.maximum_pending_connections = 4U;
    GuestPropertyServiceListener listener(path, 77U, credentials, daemon, options);

    const auto started = listener.start();
    CHECK(started.ok());
    CHECK(listener.is_running());

    struct stat socket_status {};
    CHECK(::lstat(path.c_str(), &socket_status) == 0);
    CHECK(S_ISSOCK(socket_status.st_mode));

    const int client = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    CHECK(client >= 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1U);
    CHECK(::connect(
        client,
        reinterpret_cast<const sockaddr*>(&address),
        static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + path.size() + 1U)) == 0);

    send_all(client, make_request());
    std::array<std::uint8_t, 4U> response{};
    CHECK(::recv(client, response.data(), response.size(), MSG_WAITALL) == 4);
    CHECK(response[0] == 0U && response[1] == 0U &&
          response[2] == 0U && response[3] == 0U);
    CHECK(area.read_property("test.listener", 92U).value == "ready");
    CHECK(::close(client) == 0);

    listener.stop();
    CHECK(!listener.is_running());
    CHECK(::lstat(path.c_str(), &socket_status) != 0 && errno == ENOENT);
}

void test_listener_serves_concurrent_clients() {
    const std::string path = make_socket_path();
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    CurrentUidPolicy policy;
    GuestPropertyServiceDaemon daemon(77U, policy, writer);
    PosixGuestPropertyPeerCredentialProvider credentials;
    GuestPropertyServiceListenerOptions options{};
    options.worker_count = 2U;
    options.maximum_pending_connections = 2U;
    GuestPropertyServiceListener listener(path, 77U, credentials, daemon, options);
    CHECK(listener.start().ok());

    const auto client_task = [&path](const std::string& property_name,
                                     const std::string& property_value) {
        const int client = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        CHECK(client >= 0);
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::memcpy(address.sun_path, path.c_str(), path.size() + 1U);
        CHECK(::connect(
            client,
            reinterpret_cast<const sockaddr*>(&address),
            static_cast<socklen_t>(
                offsetof(sockaddr_un, sun_path) + path.size() + 1U)) == 0);
        const auto encoded = GuestPropertyServiceProtocol::encode_set_request(
            GuestPropertyProtocolVersion::LengthPrefixedV2,
            GuestPropertySetRequest{property_name, property_value});
        CHECK(encoded.ok());
        send_all(client, encoded.value);
        std::array<std::uint8_t, 4U> response{};
        CHECK(::recv(client, response.data(), response.size(), MSG_WAITALL) == 4);
        CHECK(response[0] == 0U && response[1] == 0U &&
              response[2] == 0U && response[3] == 0U);
        CHECK(::close(client) == 0);
    };

    std::thread first(client_task, "test.concurrent.first", "one");
    std::thread second(client_task, "test.concurrent.second", "two");
    first.join();
    second.join();
    const auto first_value = area.read_property("test.concurrent.first", 92U);
    const auto second_value = area.read_property("test.concurrent.second", 92U);
    CHECK(first_value.ok() && first_value.value == "one");
    CHECK(second_value.ok() && second_value.value == "two");
    listener.stop();
}

void test_listener_does_not_unlink_preexisting_path() {
    const std::string path = make_socket_path();
    const int file = ::open(path.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    CHECK(file >= 0);
    CHECK(::write(file, "keep", 4U) == 4);
    CHECK(::close(file) == 0);

    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    DenyAllGuestPropertyAuthorizationPolicy policy;
    GuestPropertyServiceDaemon daemon(77U, policy, writer);
    PosixGuestPropertyPeerCredentialProvider credentials;
    GuestPropertyServiceListener listener(path, 77U, credentials, daemon);
    const auto started = listener.start();
    CHECK(!started.ok());

    struct stat status {};
    CHECK(::lstat(path.c_str(), &status) == 0);
    CHECK(S_ISREG(status.st_mode));
    CHECK(::unlink(path.c_str()) == 0);
}

void test_listener_rejects_invalid_configuration() {
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    DenyAllGuestPropertyAuthorizationPolicy policy;
    GuestPropertyServiceDaemon daemon(77U, policy, writer);
    PosixGuestPropertyPeerCredentialProvider credentials;
    GuestPropertyServiceListenerOptions options{};
    options.worker_count = 0U;
    GuestPropertyServiceListener listener("/tmp/invalid-property-listener.sock",
                                          77U, credentials, daemon, options);
    const auto started = listener.start();
    CHECK(!started.ok());
    CHECK(started.error.code == EngineErrorCode::InvalidArgument);
}

}  // namespace

int main() {
    test_listener_serves_guest_property_request_and_cleans_socket();
    test_listener_serves_concurrent_clients();
    test_listener_does_not_unlink_preexisting_path();
    test_listener_rejects_invalid_configuration();
    return 0;
}
