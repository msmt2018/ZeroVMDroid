#pragma once

#include "zerodroid/userspace_engine/engine_types.h"

#include <cstddef>
#include <cstdint>
#include <vector>
#include <string>

namespace zerodroid::userspace {

enum class GuestPropertyProtocolVersion : std::uint8_t {
    LegacyV1 = 1U,
    LengthPrefixedV2 = 2U
};

struct GuestPropertyProtocolLimits final {
    std::size_t maximum_name_bytes{96U};
    std::size_t maximum_value_bytes{4096U};
    std::size_t legacy_name_bytes{32U};
    std::size_t legacy_value_bytes{92U};
    std::size_t maximum_message_bytes{8192U};
};

struct GuestPropertySetRequest final {
    std::string name;
    std::string value;
};

struct GuestPropertySetResponse final {
    std::uint32_t service_error{0U};
};

constexpr std::uint32_t kGuestPropertyCommandSetV1 = 1U;
constexpr std::uint32_t kGuestPropertyCommandSetV2 = 0x00020001U;
constexpr std::uint32_t kGuestPropertyServiceSuccess = 0U;
constexpr std::uint32_t kGuestPropertyServiceErrorReadCommand = 1U;
constexpr std::uint32_t kGuestPropertyServiceErrorReadData = 2U;
constexpr std::uint32_t kGuestPropertyServiceErrorReadOnly = 3U;
constexpr std::uint32_t kGuestPropertyServiceErrorInvalidName = 4U;
constexpr std::uint32_t kGuestPropertyServiceErrorInvalidValue = 5U;
constexpr std::uint32_t kGuestPropertyServiceErrorPermissionDenied = 6U;
constexpr std::uint32_t kGuestPropertyServiceErrorInvalidCommand = 7U;
constexpr std::uint32_t kGuestPropertyServiceErrorControlMessage = 8U;
constexpr std::uint32_t kGuestPropertyServiceErrorSetFailed = 9U;

// Implements the Bionic/init property-set wire formats. The v1 frame is
// command + fixed PROP_NAME_MAX(32) + PROP_VALUE_MAX(92) fields. V2 uses
// uint32 little-endian lengths and byte strings without NUL terminators.
class GuestPropertyServiceProtocol final {
public:
    [[nodiscard]] static EngineResult<std::vector<std::uint8_t>> encode_set_request(
        GuestPropertyProtocolVersion version,
        const GuestPropertySetRequest& request,
        GuestPropertyProtocolLimits limits = {});

    [[nodiscard]] static EngineResult<GuestPropertySetRequest> decode_set_request(
        GuestPropertyProtocolVersion version,
        const std::vector<std::uint8_t>& message,
        GuestPropertyProtocolLimits limits = {});

    [[nodiscard]] static EngineResult<std::vector<std::uint8_t>> encode_set_response(
        std::uint32_t service_error);

    [[nodiscard]] static EngineResult<GuestPropertySetResponse> decode_set_response(
        GuestPropertyProtocolVersion version,
        const std::vector<std::uint8_t>& message);

    [[nodiscard]] static EngineResult<GuestPropertyProtocolVersion> select_version(
        std::uint32_t service_version);
};

}  // namespace zerodroid::userspace
