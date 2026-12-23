#include "zerodroid/userspace_engine/guest_property_service_protocol.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <new>

namespace zerodroid::userspace {
namespace {

void append_u32(std::vector<std::uint8_t>& output, std::uint32_t value) {
    output.push_back(static_cast<std::uint8_t>(value & 0xffU));
    output.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xffU));
    output.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xffU));
    output.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xffU));
}

bool read_u32(
    const std::vector<std::uint8_t>& input,
    std::size_t& offset,
    std::uint32_t& value) noexcept {
    if (offset > input.size() || input.size() - offset < 4U) {
        return false;
    }
    value = static_cast<std::uint32_t>(input[offset]) |
        (static_cast<std::uint32_t>(input[offset + 1U]) << 8U) |
        (static_cast<std::uint32_t>(input[offset + 2U]) << 16U) |
        (static_cast<std::uint32_t>(input[offset + 3U]) << 24U);
    offset += 4U;
    return true;
}

bool valid_name(const std::string& name, std::size_t maximum) noexcept {
    if (name.empty() || name.size() > maximum || name.front() == '.' ||
        name.back() == '.' || name.find("..") != std::string::npos) {
        return false;
    }
    for (const unsigned char c : name) {
        const bool valid =
            (c >= static_cast<unsigned char>('a') && c <= static_cast<unsigned char>('z')) ||
            (c >= static_cast<unsigned char>('A') && c <= static_cast<unsigned char>('Z')) ||
            (c >= static_cast<unsigned char>('0') && c <= static_cast<unsigned char>('9')) ||
            c == static_cast<unsigned char>('_') ||
            c == static_cast<unsigned char>('-') ||
            c == static_cast<unsigned char>('.');
        if (!valid) {
            return false;
        }
    }
    return true;
}

bool valid_value(const std::string& value) noexcept {
    return value.find('\0') == std::string::npos;
}

}  // namespace

EngineResult<std::vector<std::uint8_t>>
GuestPropertyServiceProtocol::encode_set_request(
    const GuestPropertyProtocolVersion version,
    const GuestPropertySetRequest& request,
    const GuestPropertyProtocolLimits limits) {
    if (!valid_name(request.name, limits.maximum_name_bytes) ||
        !valid_value(request.value)) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property set request contains an invalid name or value");
    }

    try {
        std::vector<std::uint8_t> message;
        if (version == GuestPropertyProtocolVersion::LegacyV1) {
            if (request.name.size() >= limits.legacy_name_bytes ||
                request.value.size() >= limits.legacy_value_bytes) {
                return EngineResult<std::vector<std::uint8_t>>::failure(
                    EngineErrorCode::ResourceExhausted,
                    "Guest property does not fit the legacy property protocol");
            }
            message.reserve(4U + limits.legacy_name_bytes + limits.legacy_value_bytes);
            append_u32(message, kGuestPropertyCommandSetV1);
            message.resize(4U + limits.legacy_name_bytes + limits.legacy_value_bytes, 0U);
            std::copy(request.name.begin(), request.name.end(), message.begin() + 4);
            std::copy(
                request.value.begin(), request.value.end(),
                message.begin() + static_cast<std::ptrdiff_t>(4U + limits.legacy_name_bytes));
        } else if (version == GuestPropertyProtocolVersion::LengthPrefixedV2) {
            if (request.value.size() > limits.maximum_value_bytes ||
                (request.value.size() >= limits.legacy_value_bytes &&
                 request.name.compare(0U, 3U, "ro.") != 0)) {
                return EngineResult<std::vector<std::uint8_t>>::failure(
                    EngineErrorCode::ResourceExhausted,
                    "V2 property value exceeds the configured or Bionic non-ro limit");
            }
            if (request.name.size() > std::numeric_limits<std::uint32_t>::max() ||
                request.value.size() > std::numeric_limits<std::uint32_t>::max()) {
                return EngineResult<std::vector<std::uint8_t>>::failure(
                    EngineErrorCode::ResourceExhausted,
                    "Guest property string cannot be represented by the V2 length field");
            }
            const std::size_t total = 12U + request.name.size() + request.value.size();
            if (total > limits.maximum_message_bytes) {
                return EngineResult<std::vector<std::uint8_t>>::failure(
                    EngineErrorCode::ResourceExhausted,
                    "Guest property V2 frame exceeds the configured message limit");
            }
            message.reserve(total);
            append_u32(message, kGuestPropertyCommandSetV2);
            append_u32(message, static_cast<std::uint32_t>(request.name.size()));
            message.insert(message.end(), request.name.begin(), request.name.end());
            append_u32(message, static_cast<std::uint32_t>(request.value.size()));
            message.insert(message.end(), request.value.begin(), request.value.end());
        } else {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::InvalidArgument, "Unsupported Guest property protocol version");
        }
        if (message.size() > limits.maximum_message_bytes) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::ResourceExhausted,
                "Guest property frame exceeds the configured message limit");
        }
        return EngineResult<std::vector<std::uint8_t>>::success(std::move(message));
    } catch (const std::bad_alloc&) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::ResourceExhausted,
            "Allocation failed while encoding Guest property request");
    }
}

EngineResult<GuestPropertySetRequest>
GuestPropertyServiceProtocol::decode_set_request(
    const GuestPropertyProtocolVersion version,
    const std::vector<std::uint8_t>& message,
    const GuestPropertyProtocolLimits limits) {
    if (message.size() > limits.maximum_message_bytes) {
        return EngineResult<GuestPropertySetRequest>::failure(
            EngineErrorCode::ResourceExhausted, "Guest property frame exceeds configured limit");
    }
    std::size_t offset = 0U;
    std::uint32_t command = 0U;
    if (!read_u32(message, offset, command)) {
        return EngineResult<GuestPropertySetRequest>::failure(
            EngineErrorCode::InvalidArgument, "Guest property frame is missing its command");
    }

    GuestPropertySetRequest request;
    if (version == GuestPropertyProtocolVersion::LegacyV1) {
        const std::size_t expected = 4U + limits.legacy_name_bytes + limits.legacy_value_bytes;
        if (command != kGuestPropertyCommandSetV1 || message.size() != expected) {
            return EngineResult<GuestPropertySetRequest>::failure(
                EngineErrorCode::InvalidArgument, "Malformed legacy Guest property frame");
        }
        const auto name_begin = message.begin() + 4;
        const auto name_end = name_begin +
            static_cast<std::ptrdiff_t>(limits.legacy_name_bytes);
        const auto value_end = name_end +
            static_cast<std::ptrdiff_t>(limits.legacy_value_bytes);
        const auto name_zero = std::find(name_begin, name_end, 0U);
        const auto value_zero = std::find(name_end, value_end, 0U);
        if (name_zero == name_end || value_zero == value_end ||
            std::any_of(name_zero + 1, name_end, [](std::uint8_t byte) { return byte != 0U; }) ||
            std::any_of(value_zero + 1, value_end, [](std::uint8_t byte) { return byte != 0U; })) {
            return EngineResult<GuestPropertySetRequest>::failure(
                EngineErrorCode::InvalidArgument,
                "Legacy Guest property fields are not NUL terminated or have nonzero padding");
        }
        request.name.assign(
            reinterpret_cast<const char*>(&*name_begin),
            static_cast<std::size_t>(std::distance(name_begin, name_zero)));
        request.value.assign(
            reinterpret_cast<const char*>(&*name_end),
            static_cast<std::size_t>(std::distance(name_end, value_zero)));
    } else if (version == GuestPropertyProtocolVersion::LengthPrefixedV2) {
        if (command != kGuestPropertyCommandSetV2) {
            return EngineResult<GuestPropertySetRequest>::failure(
                EngineErrorCode::InvalidArgument, "Unknown V2 Guest property command");
        }
        std::uint32_t name_length = 0U;
        if (!read_u32(message, offset, name_length) ||
            name_length > limits.maximum_name_bytes ||
            static_cast<std::size_t>(name_length) > message.size() - offset) {
            return EngineResult<GuestPropertySetRequest>::failure(
                EngineErrorCode::InvalidArgument, "Invalid V2 Guest property name length");
        }
        request.name.assign(
            message.begin() + static_cast<std::ptrdiff_t>(offset),
            message.begin() + static_cast<std::ptrdiff_t>(offset + name_length));
        offset += static_cast<std::size_t>(name_length);

        std::uint32_t value_length = 0U;
        if (!read_u32(message, offset, value_length) ||
            value_length > limits.maximum_value_bytes ||
            static_cast<std::size_t>(value_length) != message.size() - offset) {
            return EngineResult<GuestPropertySetRequest>::failure(
                EngineErrorCode::InvalidArgument, "Invalid V2 Guest property value length");
        }
        request.value.assign(
            reinterpret_cast<const char*>(message.data() + offset),
            static_cast<std::size_t>(value_length));
        if (request.value.size() >= limits.legacy_value_bytes &&
            request.name.compare(0U, 3U, "ro.") != 0) {
            return EngineResult<GuestPropertySetRequest>::failure(
                EngineErrorCode::ResourceExhausted,
                "V2 non-ro property value exceeds the Bionic value limit");
        }
    } else {
        return EngineResult<GuestPropertySetRequest>::failure(
            EngineErrorCode::InvalidArgument, "Unsupported Guest property protocol version");
    }

    if (!valid_name(request.name, limits.maximum_name_bytes) ||
        !valid_value(request.value)) {
        return EngineResult<GuestPropertySetRequest>::failure(
            EngineErrorCode::InvalidArgument, "Decoded Guest property name or value is invalid");
    }
    return EngineResult<GuestPropertySetRequest>::success(std::move(request));
}

EngineResult<std::vector<std::uint8_t>>
GuestPropertyServiceProtocol::encode_set_response(const std::uint32_t service_error) {
    try {
        std::vector<std::uint8_t> bytes;
        bytes.reserve(4U);
        append_u32(bytes, service_error);
        return EngineResult<std::vector<std::uint8_t>>::success(std::move(bytes));
    } catch (const std::bad_alloc&) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::ResourceExhausted,
            "Allocation failed while encoding Guest property response");
    }
}

EngineResult<GuestPropertySetResponse>
GuestPropertyServiceProtocol::decode_set_response(
    const GuestPropertyProtocolVersion version,
    const std::vector<std::uint8_t>& message) {
    if (version == GuestPropertyProtocolVersion::LegacyV1) {
        if (!message.empty()) {
            return EngineResult<GuestPropertySetResponse>::failure(
                EngineErrorCode::InvalidArgument,
                "Legacy property protocol acknowledges by connection close, not response bytes");
        }
        return EngineResult<GuestPropertySetResponse>::success(
            GuestPropertySetResponse{kGuestPropertyServiceSuccess});
    }
    if (version != GuestPropertyProtocolVersion::LengthPrefixedV2 ||
        message.size() != 4U) {
        return EngineResult<GuestPropertySetResponse>::failure(
            EngineErrorCode::InvalidArgument, "Malformed Guest property V2 response");
    }
    std::size_t offset = 0U;
    std::uint32_t service_error = 0U;
    if (!read_u32(message, offset, service_error)) {
        return EngineResult<GuestPropertySetResponse>::failure(
            EngineErrorCode::InvalidArgument, "Truncated Guest property V2 response");
    }
    return EngineResult<GuestPropertySetResponse>::success(
        GuestPropertySetResponse{service_error});
}

EngineResult<GuestPropertyProtocolVersion>
GuestPropertyServiceProtocol::select_version(const std::uint32_t service_version) {
    if (service_version == 0U || service_version == 1U) {
        return EngineResult<GuestPropertyProtocolVersion>::success(
            GuestPropertyProtocolVersion::LegacyV1);
    }
    return EngineResult<GuestPropertyProtocolVersion>::success(
        GuestPropertyProtocolVersion::LengthPrefixedV2);
}

}  // namespace zerodroid::userspace
