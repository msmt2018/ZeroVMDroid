#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace zerodroid::userspace {

using VmInstanceId = std::uint64_t;
using GuestFd = std::int32_t;
using HostFd = std::int32_t;
using GuestSyscallNumber = std::uint64_t;

constexpr GuestFd kInvalidGuestFd = -1;
constexpr HostFd kInvalidHostFd = -1;
constexpr std::size_t kGuestSyscallArgumentCount = 6;

enum class RuntimeState : std::uint8_t {
    Created,
    Prepared,
    Running,
    Paused,
    Stopping,
    Stopped,
    Failed
};

enum class EngineErrorCode : std::uint16_t {
    None,
    InvalidArgument,
    InvalidState,
    ResourceExhausted,
    DescriptorNotFound,
    FileNotFound,
    DescriptorOperationFailed,
    SyscallNotRegistered,
    SyscallHandlerFailed,
    InternalError,
    PermissionDenied,
    ServiceUnavailable,
    TransportFailed,
    IoError
};

struct EngineError final {
    EngineErrorCode code{EngineErrorCode::None};
    std::string message;

    [[nodiscard]] bool ok() const noexcept {
        return code == EngineErrorCode::None;
    }

    static EngineError success() {
        return {};
    }
};

template <typename T>
struct EngineResult final {
    T value{};
    EngineError error{};

    [[nodiscard]] bool ok() const noexcept {
        return error.ok();
    }

    static EngineResult success(T result) {
        return EngineResult{std::move(result), EngineError::success()};
    }

    static EngineResult failure(EngineErrorCode code, std::string message) {
        return EngineResult{T{}, EngineError{code, std::move(message)}};
    }
};

struct GuestSyscallRequest final {
    GuestSyscallNumber number{0};
    std::array<std::uint64_t, kGuestSyscallArgumentCount> arguments{};
};

struct GuestSyscallResult final {
    std::int64_t value{-1};
    std::int32_t guest_errno{0};
};

}  // namespace zerodroid::userspace
