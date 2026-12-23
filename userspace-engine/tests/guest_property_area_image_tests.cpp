#include "zerodroid/userspace_engine/guest_property_area_image.h"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace zerodroid::userspace;

namespace {

constexpr std::size_t kHeaderBytes = 128U;
constexpr std::size_t kNodeBytes = 20U;
constexpr std::size_t kInfoBytes = 96U;

void write_u32(std::vector<std::uint8_t>& bytes, std::size_t offset,
               std::uint32_t value) {
    assert(offset + sizeof(value) <= bytes.size());
    bytes[offset] = static_cast<std::uint8_t>(value & 0xffU);
    bytes[offset + 1U] = static_cast<std::uint8_t>((value >> 8U) & 0xffU);
    bytes[offset + 2U] = static_cast<std::uint8_t>((value >> 16U) & 0xffU);
    bytes[offset + 3U] = static_cast<std::uint8_t>((value >> 24U) & 0xffU);
}

void write_node(std::vector<std::uint8_t>& bytes, std::size_t data_offset,
                std::uint32_t name_length, std::uint32_t property,
                std::uint32_t left, std::uint32_t right,
                std::uint32_t children, const std::string& name) {
    const std::size_t offset = kHeaderBytes + data_offset;
    write_u32(bytes, offset, name_length);
    write_u32(bytes, offset + 4U, property);
    write_u32(bytes, offset + 8U, left);
    write_u32(bytes, offset + 12U, right);
    write_u32(bytes, offset + 16U, children);
    for (std::size_t index = 0U; index < name.size(); ++index) {
        bytes[offset + kNodeBytes + index] =
            static_cast<std::uint8_t>(name[index]);
    }
    bytes[offset + kNodeBytes + name.size()] = 0U;
}

void write_property(std::vector<std::uint8_t>& bytes,
                    std::size_t data_offset, const std::string& name,
                    const std::string& value) {
    const std::size_t offset = kHeaderBytes + data_offset;
    write_u32(bytes, offset, static_cast<std::uint32_t>(value.size() << 24U));
    for (std::size_t index = 0U; index < value.size(); ++index) {
        bytes[offset + 4U + index] = static_cast<std::uint8_t>(value[index]);
    }
    bytes[offset + 4U + value.size()] = 0U;
    for (std::size_t index = 0U; index < name.size(); ++index) {
        bytes[offset + kInfoBytes + index] =
            static_cast<std::uint8_t>(name[index]);
    }
    bytes[offset + kInfoBytes + name.size()] = 0U;
}

std::vector<std::uint8_t> make_valid_area() {
    constexpr std::uint32_t kRootOffset = 0U;
    constexpr std::uint32_t kRoOffset = 20U;
    constexpr std::uint32_t kBuildOffset = 44U;
    constexpr std::uint32_t kLocaleOffset = 72U;
    constexpr std::uint32_t kSdkOffset = 100U;
    constexpr std::uint32_t kSdkInfoOffset = 128U;
    constexpr std::uint32_t kLocaleInfoOffset = 240U;
    constexpr std::size_t kBytesUsed = 348U;

    std::vector<std::uint8_t> bytes(kHeaderBytes + kBytesUsed, 0U);
    write_u32(bytes, 0U, static_cast<std::uint32_t>(kBytesUsed));
    write_u32(bytes, 4U, 12U);
    write_u32(bytes, 8U, 0x504f5250U);
    write_u32(bytes, 12U, 0xfc6ed0abU);

    write_node(bytes, kRootOffset, 0U, 0U, 0U, 0U, kRoOffset, "");
    write_node(bytes, kRoOffset, 2U, 0U, 0U, 0U, kBuildOffset, "ro");
    write_node(bytes, kBuildOffset, 5U, 0U, 0U, kLocaleOffset, kSdkOffset, "build");
    write_node(bytes, kLocaleOffset, 6U, kLocaleInfoOffset, 0U, 0U, 0U,
               "locale");
    write_node(bytes, kSdkOffset, 3U, kSdkInfoOffset, 0U, 0U, 0U, "sdk");
    write_property(bytes, kSdkInfoOffset, "ro.build.sdk", "35");
    write_property(bytes, kLocaleInfoOffset, "ro.locale", "en-GB");
    return bytes;
}

void test_parse_and_read() {
    auto parsed = GuestPropertyAreaImage::parse(make_valid_area());
    assert(parsed.ok());
    assert(parsed.value.area_serial() == 12U);
    assert(parsed.value.properties().size() == 2U);

    const auto sdk = parsed.value.read_property("ro.build.sdk", 2U);
    assert(sdk.ok() && sdk.value == "35");
    const auto locale = parsed.value.read_property("ro.locale", 8U);
    assert(locale.ok() && locale.value == "en-GB");

    const auto short_read = parsed.value.read_property("ro.locale", 2U);
    assert(!short_read.ok());
    assert(short_read.error.code == EngineErrorCode::ResourceExhausted);

    const auto missing = parsed.value.read_property("ro.unknown", 16U);
    assert(!missing.ok());
    assert(missing.error.code == EngineErrorCode::FileNotFound);
}

void test_header_and_bounds_rejection() {
    auto bad_magic = make_valid_area();
    write_u32(bad_magic, 8U, 0U);
    auto result = GuestPropertyAreaImage::parse(std::move(bad_magic));
    assert(!result.ok());
    assert(result.error.code == EngineErrorCode::InvalidArgument);

    auto bad_version = make_valid_area();
    write_u32(bad_version, 12U, 0x45434f76U);
    result = GuestPropertyAreaImage::parse(std::move(bad_version));
    assert(!result.ok());
    assert(result.error.code == EngineErrorCode::InvalidArgument);

    auto bad_bytes_used = make_valid_area();
    write_u32(bad_bytes_used, 0U, 0xffffffffU);
    result = GuestPropertyAreaImage::parse(std::move(bad_bytes_used));
    assert(!result.ok());
    assert(result.error.code == EngineErrorCode::InvalidArgument);

    auto short_image = make_valid_area();
    short_image.resize(kHeaderBytes - 1U);
    result = GuestPropertyAreaImage::parse(std::move(short_image));
    assert(!result.ok());
}

void test_trie_corruption_rejection() {
    auto cyclic = make_valid_area();
    write_u32(cyclic, kHeaderBytes + 20U + 16U, 20U);
    auto result = GuestPropertyAreaImage::parse(std::move(cyclic));
    assert(!result.ok());
    assert(result.error.code == EngineErrorCode::InvalidArgument);

    auto out_of_range = make_valid_area();
    write_u32(out_of_range, kHeaderBytes + 20U + 16U, 0xfffffff0U);
    result = GuestPropertyAreaImage::parse(std::move(out_of_range));
    assert(!result.ok());

    auto bad_node_name = make_valid_area();
    bad_node_name[kHeaderBytes + 20U + kNodeBytes + 2U] =
        static_cast<std::uint8_t>('x');
    result = GuestPropertyAreaImage::parse(std::move(bad_node_name));
    assert(!result.ok());
}

void test_property_record_validation() {
    auto bad_serial = make_valid_area();
    write_u32(bad_serial, kHeaderBytes + 128U, 0x02000001U);
    auto result = GuestPropertyAreaImage::parse(std::move(bad_serial));
    assert(!result.ok());
    assert(result.error.code == EngineErrorCode::InvalidState);

    auto bad_value_terminator = make_valid_area();
    bad_value_terminator[kHeaderBytes + 128U + 4U + 2U] =
        static_cast<std::uint8_t>('x');
    result = GuestPropertyAreaImage::parse(std::move(bad_value_terminator));
    assert(!result.ok());

    auto bad_property_name = make_valid_area();
    bad_property_name[kHeaderBytes + 128U + kInfoBytes] =
        static_cast<std::uint8_t>('x');
    result = GuestPropertyAreaImage::parse(std::move(bad_property_name));
    assert(!result.ok());
}

void test_configurable_limits() {
    GuestPropertyAreaImageOptions options;
    options.maximum_properties = 1U;
    auto result = GuestPropertyAreaImage::parse(make_valid_area(), options);
    assert(!result.ok());
    assert(result.error.code == EngineErrorCode::ResourceExhausted);

    options = GuestPropertyAreaImageOptions{};
    options.maximum_trie_nodes = 2U;
    result = GuestPropertyAreaImage::parse(make_valid_area(), options);
    assert(!result.ok());
    assert(result.error.code == EngineErrorCode::ResourceExhausted);

    options = GuestPropertyAreaImageOptions{};
    options.maximum_image_bytes = 128U;
    result = GuestPropertyAreaImage::parse(make_valid_area(), options);
    assert(!result.ok());
    assert(result.error.code == EngineErrorCode::ResourceExhausted);
}

}  // namespace

int main() {
    test_parse_and_read();
    test_header_and_bounds_rejection();
    test_trie_corruption_rejection();
    test_property_record_validation();
    test_configurable_limits();
    return 0;
}
