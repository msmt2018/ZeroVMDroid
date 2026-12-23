#include "zerodroid/userspace_engine/guest_property_service_socket_transport.h"

#include <cstdlib>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

#define CHECK(condition) do { if (!(condition)) std::abort(); } while (false)

using namespace zerodroid::userspace;

class Endpoint final : public GuestPropertySocketEndpointProvider {
public:
    explicit Endpoint(std::string path) : path_(std::move(path)) {}

    EngineResult<std::string> socket_path(const VmInstanceId id) const override {
        if (id != 42U) {
            return EngineResult<std::string>::failure(
                EngineErrorCode::InvalidArgument, "unexpected VM id");
        }
        return EngineResult<std::string>::success(path_);
    }

private:
    std::string path_;
};

class UnixServer final {
public:
    explicit UnixServer(const bool v2) : v2_(v2) {
        const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        CHECK(fd >= 0);
        server_fd_ = fd;
        path_ = "/tmp/zerodroid-property-" + std::to_string(::getpid()) +
                (v2 ? "-v2.sock" : "-v1.sock");
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::memcpy(address.sun_path, path_.c_str(), path_.size() + 1U);
        ::unlink(path_.c_str());
        assert(::bind(server_fd_, reinterpret_cast<const sockaddr*>(&address),
                      static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) +
                                             path_.size() + 1U)) == 0);
        assert(::listen(server_fd_, 1) == 0);
        worker_ = std::thread([this]() { serve(); });
    }

    ~UnixServer() {
        if (worker_.joinable()) {
            worker_.join();
        }
        if (server_fd_ >= 0) {
            ::close(server_fd_);
        }
        ::unlink(path_.c_str());
    }

    void wait() {
        if (worker_.joinable()) {
            worker_.join();
        }
    }

    const std::string& path() const { return path_; }
    const std::vector<std::uint8_t>& received() const { return received_; }

private:
    void serve() {
        const int client = ::accept(server_fd_, nullptr, nullptr);
        assert(client >= 0);
        std::uint8_t buffer[256]{};
        const ssize_t count = ::recv(client, buffer, sizeof(buffer), 0);
        assert(count > 0);
        received_.assign(buffer, buffer + count);
        if (v2_) {
            const std::uint8_t result[4]{0U, 0U, 0U, 0U};
            assert(::send(client, result, sizeof(result), 0) ==
                   static_cast<ssize_t>(sizeof(result)));
        }
        ::close(client);
    }

    int server_fd_{-1};
    std::string path_;
    bool v2_;
    std::vector<std::uint8_t> received_;
    std::thread worker_;
};

void test_v2_transaction() {
    UnixServer server(true);
    Endpoint endpoint(server.path());
    PosixGuestPropertySocketTransport transport(endpoint);
    const std::vector<std::uint8_t> request{1U, 2U, 3U, 4U, 5U};
    const auto result = transport.transact(42U, request, true);
    assert(result.ok());
    server.wait();
    assert(result.value == std::vector<std::uint8_t>({0U, 0U, 0U, 0U}));
    assert(server.received() == request);
}

void test_v1_close_acknowledgement() {
    UnixServer server(false);
    Endpoint endpoint(server.path());
    PosixGuestPropertySocketTransport transport(endpoint);
    const std::vector<std::uint8_t> request{9U, 8U, 7U};
    const auto result = transport.transact(42U, request, false);
    assert(result.ok());
    server.wait();
    assert(result.value.empty());
    assert(server.received() == request);
}

void test_invalid_endpoint() {
    Endpoint endpoint("");
    PosixGuestPropertySocketTransport transport(endpoint);
    const auto result = transport.transact(42U, {1U}, false);
    assert(!result.ok());
    assert(result.error.code == EngineErrorCode::InvalidArgument);
}

}  // namespace

int main() {
    test_v2_transaction();
    test_v1_close_acknowledgement();
    test_invalid_endpoint();
    return 0;
}
