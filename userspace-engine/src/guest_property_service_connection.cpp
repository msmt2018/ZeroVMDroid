#include "zerodroid/userspace_engine/guest_property_service_connection.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdint>
#include <new>
#include <poll.h>
#include <new>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>
#include <utility>
#include <vector>

namespace zerodroid::userspace {
namespace {

using Clock = std::chrono::steady_clock;

int remaining_timeout_ms(const Clock::time_point deadline) noexcept {
    const auto now = Clock::now();
    if (now >= deadline) {
        return 0;
    }
    const auto remaining =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
    if (remaining >= static_cast<long long>(INT_MAX)) {
        return INT_MAX;
    }
    return static_cast<int>(std::max<long long>(1LL, remaining));
}

EngineResult<bool> wait_for_fd(
    const int fd,
    const short events,
    const Clock::time_point deadline) {
    for (;;) {
        pollfd descriptor{};
        descriptor.fd = fd;
        descriptor.events = events;
        const int timeout = remaining_timeout_ms(deadline);
        if (timeout == 0) {
            return EngineResult<bool>::failure(
                EngineErrorCode::TransportFailed, "Guest property socket I/O timed out");
        }
        const int status = ::poll(&descriptor, 1U, timeout);
        if (status > 0) {
            if ((descriptor.revents & (POLLERR | POLLNVAL)) != 0) {
                return EngineResult<bool>::failure(
                    EngineErrorCode::IoError, "Guest property socket reported an I/O error");
            }
            if ((descriptor.revents & (events | POLLHUP)) != 0) {
                return EngineResult<bool>::success(true);
            }
            continue;
        }
        if (status == 0) {
            return EngineResult<bool>::failure(
                EngineErrorCode::TransportFailed, "Guest property socket I/O timed out");
        }
        if (errno != EINTR) {
            return EngineResult<bool>::failure(
                EngineErrorCode::IoError, "poll failed for Guest property socket");
        }
    }
}

EngineResult<bool> read_exact(
    const int fd,
    std::uint8_t* destination,
    const std::size_t size,
    const Clock::time_point deadline) {
    std::size_t offset = 0U;
    while (offset < size) {
        const auto ready = wait_for_fd(fd, POLLIN, deadline);
        if (!ready.ok()) {
            return ready;
        }
        const ssize_t count = ::recv(fd, destination + offset, size - offset, 0);
        if (count > 0) {
            offset += static_cast<std::size_t>(count);
            continue;
        }
        if (count == 0) {
            return EngineResult<bool>::failure(
                EngineErrorCode::TransportFailed, "Guest property peer closed a truncated frame");
        }
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
            continue;
        }
        return EngineResult<bool>::failure(
            EngineErrorCode::IoError, "recv failed for Guest property socket");
    }
    return EngineResult<bool>::success(true);
}

EngineResult<bool> write_exact(
    const int fd,
    const std::uint8_t* source,
    const std::size_t size,
    const Clock::time_point deadline) {
    std::size_t offset = 0U;
    while (offset < size) {
        const auto ready = wait_for_fd(fd, POLLOUT, deadline);
        if (!ready.ok()) {
            return ready;
        }
        const ssize_t count = ::send(
            fd, source + offset, size - offset, MSG_NOSIGNAL);
        if (count > 0) {
            offset += static_cast<std::size_t>(count);
            continue;
        }
        if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
            continue;
        }
        return EngineResult<bool>::failure(
            EngineErrorCode::IoError, "send failed for Guest property socket");
    }
    return EngineResult<bool>::success(true);
}

std::uint32_t read_u32(const std::uint8_t* bytes) noexcept {
    return static_cast<std::uint32_t>(bytes[0]) |
        (static_cast<std::uint32_t>(bytes[1]) << 8U) |
        (static_cast<std::uint32_t>(bytes[2]) << 16U) |
        (static_cast<std::uint32_t>(bytes[3]) << 24U);
}

void append_u32(std::vector<std::uint8_t>& bytes, const std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xffU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xffU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xffU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xffU));
}

EngineResult<std::vector<std::uint8_t>> read_frame(
    const int fd,
    const GuestPropertyProtocolLimits& limits,
    const std::size_t maximum_message_bytes,
    const Clock::time_point deadline,
    GuestPropertyProtocolVersion& version) {
    std::vector<std::uint8_t> frame;
    try {
        frame.resize(4U);
        auto read = read_exact(fd, frame.data(), frame.size(), deadline);
        if (!read.ok()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                read.error.code, read.error.message);
        }
        const std::uint32_t command = read_u32(frame.data());
        if (command == kGuestPropertyCommandSetV1) {
            version = GuestPropertyProtocolVersion::LegacyV1;
            if (maximum_message_bytes < 4U ||
                limits.legacy_name_bytes > maximum_message_bytes - 4U ||
                limits.legacy_value_bytes >
                    maximum_message_bytes - 4U - limits.legacy_name_bytes) {
                return EngineResult<std::vector<std::uint8_t>>::failure(
                    EngineErrorCode::ResourceExhausted,
                    "Legacy Guest property frame exceeds connection limit");
            }
            const std::size_t total =
                4U + limits.legacy_name_bytes + limits.legacy_value_bytes;
            if (total > maximum_message_bytes) {
                return EngineResult<std::vector<std::uint8_t>>::failure(
                    EngineErrorCode::ResourceExhausted,
                    "Legacy Guest property frame exceeds connection limit");
            }
            frame.resize(total);
            read = read_exact(fd, frame.data() + 4U, total - 4U, deadline);
            if (!read.ok()) {
                return EngineResult<std::vector<std::uint8_t>>::failure(
                    read.error.code, read.error.message);
            }
            return EngineResult<std::vector<std::uint8_t>>::success(std::move(frame));
        }
        if (command != kGuestPropertyCommandSetV2) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::InvalidArgument, "Unknown Guest property command");
        }

        version = GuestPropertyProtocolVersion::LengthPrefixedV2;
        if (maximum_message_bytes < 12U) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::ResourceExhausted, "Connection frame limit is too small");
        }
        std::uint8_t length_bytes[4]{};
        read = read_exact(fd, length_bytes, sizeof(length_bytes), deadline);
        if (!read.ok()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                read.error.code, read.error.message);
        }
        const std::uint32_t name_length = read_u32(length_bytes);
        if (name_length == 0U || name_length > limits.maximum_name_bytes ||
            static_cast<std::size_t>(name_length) > maximum_message_bytes - 12U) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::InvalidArgument, "Invalid Guest property name length");
        }
        append_u32(frame, name_length);
        const std::size_t name_offset = frame.size();
        frame.resize(name_offset + static_cast<std::size_t>(name_length));
        read = read_exact(fd, frame.data() + name_offset, name_length, deadline);
        if (!read.ok()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                read.error.code, read.error.message);
        }

        read = read_exact(fd, length_bytes, sizeof(length_bytes), deadline);
        if (!read.ok()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                read.error.code, read.error.message);
        }
        const std::uint32_t value_length = read_u32(length_bytes);
        if (frame.size() > maximum_message_bytes - 4U) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::ResourceExhausted,
                "Guest property frame exceeds connection limit");
        }
        const std::size_t current_size = frame.size() + 4U;
        if (value_length > limits.maximum_value_bytes ||
            static_cast<std::size_t>(value_length) > maximum_message_bytes - current_size) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::InvalidArgument, "Invalid Guest property value length");
        }
        append_u32(frame, value_length);
        const std::size_t value_offset = frame.size();
        frame.resize(value_offset + static_cast<std::size_t>(value_length));
        read = read_exact(fd, frame.data() + value_offset, value_length, deadline);
        if (!read.ok()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                read.error.code, read.error.message);
        }
        return EngineResult<std::vector<std::uint8_t>>::success(std::move(frame));
    } catch (const std::bad_alloc&) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::ResourceExhausted,
            "Allocation failed while receiving Guest property frame");
    }
}

}  // namespace

GuestPropertyServiceConnection::GuestPropertyServiceConnection(
    const int accepted_socket_fd,
    const VmInstanceId instance_id,
    const GuestPropertyPeerCredentialProvider& credential_provider,
    GuestPropertyServiceDaemon& daemon,
    const GuestPropertyServiceConnectionOptions options)
    : accepted_socket_fd_(accepted_socket_fd),
      instance_id_(instance_id),
      credential_provider_(credential_provider),
      daemon_(daemon),
      options_(options) {}

EngineResult<GuestPropertyServiceConnectionResult>
GuestPropertyServiceConnection::handle() const {
    if (accepted_socket_fd_ < 0 || instance_id_ == 0U ||
        options_.io_timeout.count() <= 0 ||
        options_.maximum_message_bytes < 4U ||
        options_.maximum_message_bytes > options_.protocol_limits.maximum_message_bytes) {
        return EngineResult<GuestPropertyServiceConnectionResult>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property connection descriptor, VM ID, timeout, or limits are invalid");
    }

    const auto identity =
        credential_provider_.read_peer_identity(accepted_socket_fd_, instance_id_);
    if (!identity.ok()) {
        return EngineResult<GuestPropertyServiceConnectionResult>::failure(
            identity.error.code, identity.error.message);
    }
    if (identity.value.instance_id != instance_id_) {
        return EngineResult<GuestPropertyServiceConnectionResult>::failure(
            EngineErrorCode::PermissionDenied,
            "Peer credential provider returned a mismatched VM instance");
    }

    const Clock::time_point deadline = Clock::now() + options_.io_timeout;
    GuestPropertyProtocolVersion version = GuestPropertyProtocolVersion::LegacyV1;
    const auto frame = read_frame(
        accepted_socket_fd_,
        options_.protocol_limits,
        options_.maximum_message_bytes,
        deadline,
        version);
    if (!frame.ok()) {
        return EngineResult<GuestPropertyServiceConnectionResult>::failure(
            frame.error.code, frame.error.message);
    }

    GuestPropertyServiceConnectionResult result{};
    result.dispatch = daemon_.handle_request(version, frame.value, identity.value);
    if (version == GuestPropertyProtocolVersion::LengthPrefixedV2) {
        if (result.dispatch.response.size() != 4U) {
            return EngineResult<GuestPropertyServiceConnectionResult>::failure(
                EngineErrorCode::InternalError,
                "Guest property daemon returned an invalid V2 response frame");
        }
        const auto written = write_exact(
            accepted_socket_fd_,
            result.dispatch.response.data(),
            result.dispatch.response.size(),
            deadline);
        if (!written.ok()) {
            return EngineResult<GuestPropertyServiceConnectionResult>::failure(
                written.error.code, written.error.message);
        }
    }
    result.close_connection = true;
    return EngineResult<GuestPropertyServiceConnectionResult>::success(std::move(result));
}

}  // namespace zerodroid::userspace
