#include "zerodroid/userspace_engine/guest_arm64_abi.h"

#include <limits>

namespace zerodroid::userspace {

bool GuestArm64Abi::host_supports_native_execution() noexcept {
#if defined(__aarch64__)
    return true;
#else
    return false;
#endif
}

EngineError GuestArm64Abi::validate_entry(
    std::uint64_t entry_point,
    std::uint64_t stack_pointer) noexcept {
    if (!host_supports_native_execution()) {
        return EngineError{
            EngineErrorCode::InvalidState,
            "native Guest ARM64 execution requires an AArch64 Host process"
        };
    }
    if (entry_point == 0U || stack_pointer == 0U ||
        (entry_point & 0x3U) != 0U || (stack_pointer & 0xFU) != 0U ||
        entry_point > std::numeric_limits<std::uintptr_t>::max() ||
        stack_pointer > std::numeric_limits<std::uintptr_t>::max()) {
        return EngineError{
            EngineErrorCode::InvalidArgument,
            "Guest ARM64 entry must be non-zero, instruction-aligned and stack-aligned"
        };
    }
    return EngineError::success();
}

}  // namespace zerodroid::userspace
