#include "zerodroid/userspace_engine/guest_property_service_socket_transport.h"

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace zerodroid::userspace {
namespace {

class UniqueFd final {
public:
    explicit UniqueFd(const int fd = -1) noexcept : fd_(fd) {}
    ~UniqueFd() { reset(); }

    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;

    UniqueFd(UniqueFd&& other) noexcept : fd_(other.release()) {}
    UniqueFd& operator=(UniqueFd&& other) noexcept {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    [[nodiscard]] int get() const noexcept { return fd_; }
    [[nodiscard]] int release() noexcept {
        const int result = fd_;
        fd_ = -1;
        return result;
    }
    void reset(const int fd = -1) noexcept {
        if (fd_ >= 0) {
            while (::close(fd_) < 0 && errno == EINTR) {
            }
        }
        fd_ = fd;
    }

private:
    int fd_;
};

EngineError transport_error(const EngineErrorCode code, const char* operation) {
    return EngineError{code, std::string(operation) + ": " + std::strerror(errno)};
}

int bounded_timeout(const std::chrono::milliseconds timeout) {
    if (timeout.count() <= 0) {
        return 1;
    }
    return static_cast<int>(std::min<std::int64_t>(
        timeout.count(), static_cast<std::int64_t>(std::numeric_limits<int>::max())));
}

EngineResult<bool> wait_fd(
    const int fd,
    const short events,
    const std::chrono::milliseconds timeout,
    const char* operation) {
    pollfd descriptor{};
    descriptor.fd = fd;
    descriptor.events = events;
    int result = 0;
    do {
        result = ::poll(&descriptor, 1U, bounded_timeout(timeout));
    } while (result < 0 && errno == EINTR);

    if (result == 0) {
        return EngineResult<bool>::failure(
            EngineErrorCode::TransportFailed,
            std::string(operation) + ": timed out");
    }
    if (result < 0) {
        return EngineResult<bool>::failure(
            EngineErrorCode::TransportFailed,
            transport_error(EngineErrorCode::TransportFailed, operation).message);
    }
    if ((descriptor.revents & (POLLERR | POLLNVAL)) != 0) {
        return EngineResult<bool>::failure(
            EngineErrorCode::TransportFailed,
            std::string(operation) + ": socket reported an error");
    }
    return EngineResult<bool>::success((descriptor.revents & events) != 0 ||
                                       (descriptor.revents & POLLHUP) != 0);
}

EngineResult<bool> write_all(
    const int fd,
    const std::vector<std::uint8_t>& bytes,
    const std::chrono::milliseconds timeout) {
    std::size_t offset = 0U;
    while (offset < bytes.size()) {
        const auto ready = wait_fd(fd, POLLOUT, timeout, "property socket write");
        if (!ready.ok()) {
            return ready;
        }
        const ssize_t count = ::send(
            fd, bytes.data() + offset, bytes.size() - offset, MSG_NOSIGNAL);
        if (count < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            return EngineResult<bool>::failure(
                EngineErrorCode::TransportFailed,
                transport_error(EngineErrorCode::TransportFailed,
                                "property socket send").message);
        }
        if (count == 0) {
            return EngineResult<bool>::failure(
                EngineErrorCode::TransportFailed,
                "property socket closed during request write");
        }
        offset += static_cast<std::size_t>(count);
    }
    return EngineResult<bool>::success(true);
}

EngineResult<std::vector<std::uint8_t>> read_v2_response(
    const int fd,
    const GuestPropertySocketTransportOptions& options) {
    std::vector<std::uint8_t> response;
    response.reserve(4U);
    while (response.size() < 4U) {
        const auto ready = wait_fd(fd, POLLIN, options.io_timeout,
                                   "property socket response");
        if (!ready.ok()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                ready.error.code, ready.error.message);
        }
        std::array<std::uint8_t, 4U> buffer{};
        const std::size_t remaining = 4U - response.size();
        const ssize_t count = ::recv(fd, buffer.data(), remaining, 0);
        if (count < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::TransportFailed,
                transport_error(EngineErrorCode::TransportFailed,
                                "property socket receive").message);
        }
        if (count == 0) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::TransportFailed,
                "property socket closed before the v2 response was complete");
        }
        response.insert(response.end(), buffer.begin(),
                        buffer.begin() + count);
    }
    std::uint8_t extra = 0U;
    const ssize_t extra_count = ::recv(fd, &extra, 1U, MSG_DONTWAIT);
    if (extra_count > 0) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::IoError,
            "property socket returned trailing bytes after the v2 response");
    }
    return EngineResult<std::vector<std::uint8_t>>::success(std::move(response));
}

EngineResult<std::vector<std::uint8_t>> await_v1_close(
    const int fd,
    const GuestPropertySocketTransportOptions& options) {
    std::array<std::uint8_t, 16U> buffer{};
    for (;;) {
        const auto ready = wait_fd(fd, POLLIN, options.io_timeout,
                                   "legacy property socket acknowledgement");
        if (!ready.ok()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                ready.error.code, ready.error.message);
        }
        const ssize_t count = ::recv(fd, buffer.data(), buffer.size(), 0);
        if (count < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::TransportFailed,
                transport_error(EngineErrorCode::TransportFailed,
                                "legacy property socket acknowledgement").message);
        }
        if (count == 0) {
            return EngineResult<std::vector<std::uint8_t>>::success({});
        }
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::IoError,
            "legacy property service sent unexpected acknowledgement bytes");
    }
}

}  // namespace

PosixGuestPropertySocketTransport::PosixGuestPropertySocketTransport(
    const GuestPropertySocketEndpointProvider& endpoint_provider,
    const GuestPropertySocketTransportOptions options)
    : endpoint_provider_(endpoint_provider), options_(options) {}

EngineResult<std::vector<std::uint8_t>>
PosixGuestPropertySocketTransport::transact(
    const VmInstanceId instance_id,
    const std::vector<std::uint8_t>& request,
    const bool response_expected) {
    if (request.empty()) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::InvalidArgument,
            "property socket request must not be empty");
    }
    if (options_.maximum_response_bytes < 4U) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::InvalidArgument,
            "property socket response limit must allow a four-byte result");
    }

    const auto endpoint = endpoint_provider_.socket_path(instance_id);
    if (!endpoint.ok()) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            endpoint.error.code, endpoint.error.message);
    }
    if (endpoint.value.empty() ||
        endpoint.value.find('\\0') != std::string::npos ||
        endpoint.value.size() >= sizeof(sockaddr_un::sun_path)) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property socket path is empty or exceeds AF_UNIX limits");
    }

    UniqueFd socket_fd(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (socket_fd.get() < 0) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::TransportFailed,
            transport_error(EngineErrorCode::TransportFailed,
                            "create Guest property socket").message);
    }

    const int original_flags = ::fcntl(socket_fd.get(), F_GETFL, 0);
    if (original_flags < 0 ||
        ::fcntl(socket_fd.get(), F_SETFL, original_flags | O_NONBLOCK) < 0) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::TransportFailed,
            transport_error(EngineErrorCode::TransportFailed,
                            "configure Guest property socket").message);
    }

    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, endpoint.value.c_str(), endpoint.value.size() + 1U);
    const socklen_t address_length = static_cast<socklen_t>(
        offsetof(sockaddr_un, sun_path) + endpoint.value.size() + 1U);
    int connect_result = ::connect(
        socket_fd.get(), reinterpret_cast<const sockaddr*>(&address), address_length);
    if (connect_result < 0 && errno != EINPROGRESS) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::TransportFailed,
            transport_error(EngineErrorCode::TransportFailed,
                            "connect Guest property socket").message);
    }
    if (connect_result < 0) {
        const auto ready = wait_fd(socket_fd.get(), POLLOUT, options_.connect_timeout,
                                   "connect Guest property socket");
        if (!ready.ok()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                ready.error.code, ready.error.message);
        }
        int socket_error = 0;
        socklen_t error_length = sizeof(socket_error);
        if (::getsockopt(socket_fd.get(), SOL_SOCKET, SO_ERROR,
                         &socket_error, &error_length) < 0) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::TransportFailed,
                transport_error(EngineErrorCode::TransportFailed,
                                "inspect Guest property socket connection").message);
        }
        if (socket_error != 0) {
            errno = socket_error;
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::TransportFailed,
                transport_error(EngineErrorCode::TransportFailed,
                                "connect Guest property socket").message);
        }
    }

    if (::fcntl(socket_fd.get(), F_SETFL, original_flags) < 0) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::TransportFailed,
            transport_error(EngineErrorCode::TransportFailed,
                            "restore Guest property socket flags").message);
    }

    const auto written = write_all(socket_fd.get(), request, options_.io_timeout);
    if (!written.ok()) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            written.error.code, written.error.message);
    }
    if (response_expected) {
        return read_v2_response(socket_fd.get(), options_);
    }
    return await_v1_close(socket_fd.get(), options_);
}

void PosixGuestPropertySocketTransport::close(const VmInstanceId) noexcept {
    // Connections are request-scoped and are closed by UniqueFd after transact.
}

}  // namespace zerodroid::userspace
