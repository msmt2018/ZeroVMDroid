#include "zerodroid/userspace_engine/guest_property_area_image.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <limits>
#include <new>
#include <set>
#include <utility>

namespace zerodroid::userspace {
namespace {

constexpr std::uint32_t kPropertyAreaMagic = 0x504f5250U;
constexpr std::uint32_t kPropertyAreaVersion = 0xfc6ed0abU;
constexpr std::size_t kAreaHeaderBytes = 128U;
constexpr std::size_t kTrieNodeFixedBytes = 20U;
constexpr std::size_t kTrieNodeNameOffset = 20U;
constexpr std::size_t kPropertyInfoFixedBytes = 96U;
constexpr std::size_t kPropertyValueBytes = 92U;

struct TrieNode final {
    std::uint32_t offset{0U};
    std::uint32_t property_offset{0U};
    std::uint32_t left_offset{0U};
    std::uint32_t right_offset{0U};
    std::uint32_t children_offset{0U};
    std::string segment;
};

std::uint32_t read_u32(
    const std::vector<std::uint8_t>& bytes,
    const std::size_t offset) noexcept {
    std::uint32_t value = 0U;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

bool valid_segment(const std::string& segment) noexcept {
    if (segment.empty()) {
        return false;
    }
    for (const unsigned char character : segment) {
        const bool valid =
            (character >= static_cast<unsigned char>('a') &&
             character <= static_cast<unsigned char>('z')) ||
            (character >= static_cast<unsigned char>('A') &&
             character <= static_cast<unsigned char>('Z')) ||
            (character >= static_cast<unsigned char>('0') &&
             character <= static_cast<unsigned char>('9')) ||
            character == static_cast<unsigned char>('_') ||
            character == static_cast<unsigned char>('-');
        if (!valid) {
            return false;
        }
    }
    return true;
}

int compare_segments(
    const std::string& left,
    const std::string& right) noexcept {
    if (left.size() < right.size()) {
        return -1;
    }
    if (left.size() > right.size()) {
        return 1;
    }
    const int comparison = left.compare(right);
    return comparison < 0 ? -1 : (comparison > 0 ? 1 : 0);
}

EngineResult<TrieNode> read_trie_node(
    const std::vector<std::uint8_t>& image,
    const std::size_t data_begin,
    const std::size_t data_end,
    const std::uint32_t offset,
    const GuestPropertyAreaImageOptions& options,
    const bool root) {
    if (static_cast<std::size_t>(offset) > data_end - data_begin) {
        return EngineResult<TrieNode>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property trie node offset exceeds used data");
    }
    const std::size_t node_offset =
        data_begin + static_cast<std::size_t>(offset);
    if (data_end - node_offset < kTrieNodeFixedBytes ||
        (offset % alignof(std::uint32_t)) != 0U) {
        return EngineResult<TrieNode>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property trie node offset is out of bounds or misaligned");
    }

    const std::uint32_t name_length = read_u32(image, node_offset);
    TrieNode node;
    node.offset = offset;
    node.property_offset = read_u32(image, node_offset + 4U);
    node.left_offset = read_u32(image, node_offset + 8U);
    node.right_offset = read_u32(image, node_offset + 12U);
    node.children_offset = read_u32(image, node_offset + 16U);

    if (root) {
        if (name_length != 0U || offset != 0U) {
            return EngineResult<TrieNode>::failure(
                EngineErrorCode::InvalidArgument,
                "Bionic property area root node is malformed");
        }
        return EngineResult<TrieNode>::success(std::move(node));
    }

    if (name_length == 0U ||
        static_cast<std::size_t>(name_length) > options.maximum_name_bytes ||
        data_end - node_offset <= kTrieNodeNameOffset ||
        static_cast<std::size_t>(name_length) >
            data_end - node_offset - kTrieNodeNameOffset - 1U) {
        return EngineResult<TrieNode>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property trie node name length is invalid");
    }

    const std::size_t name_offset = node_offset + kTrieNodeNameOffset;
    const std::size_t terminator_offset =
        name_offset + static_cast<std::size_t>(name_length);
    if (image[terminator_offset] != 0U) {
        return EngineResult<TrieNode>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property trie node name is not NUL terminated");
    }

    node.segment.assign(
        reinterpret_cast<const char*>(image.data() + name_offset),
        static_cast<std::size_t>(name_length));
    if (!valid_segment(node.segment)) {
        return EngineResult<TrieNode>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property trie node contains an invalid name segment");
    }
    return EngineResult<TrieNode>::success(std::move(node));
}

EngineResult<GuestPropertyRecord> read_property_info(
    const std::vector<std::uint8_t>& image,
    const std::size_t data_begin,
    const std::size_t data_end,
    const std::uint32_t offset,
    const std::string& expected_name,
    const GuestPropertyAreaImageOptions& options) {
    if (offset == 0U ||
        static_cast<std::size_t>(offset) > data_end - data_begin) {
        return EngineResult<GuestPropertyRecord>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property info offset exceeds used data");
    }
    const std::size_t info_offset =
        data_begin + static_cast<std::size_t>(offset);
    if (data_end - info_offset < kPropertyInfoFixedBytes ||
        (offset % alignof(std::uint32_t)) != 0U) {
        return EngineResult<GuestPropertyRecord>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property info offset is out of bounds or misaligned");
    }

    const std::uint32_t serial = read_u32(image, info_offset);
    if ((serial & 1U) != 0U) {
        return EngineResult<GuestPropertyRecord>::failure(
            EngineErrorCode::InvalidState,
            "Bionic property value is being modified");
    }
    const std::size_t value_length =
        static_cast<std::size_t>(serial >> 24U);
    if (value_length > options.maximum_value_bytes ||
        value_length >= kPropertyValueBytes) {
        return EngineResult<GuestPropertyRecord>::failure(
            EngineErrorCode::ResourceExhausted,
            "Bionic property value exceeds the configured limit");
    }

    const std::size_t value_offset = info_offset + 4U;
    if (image[value_offset + value_length] != 0U) {
        return EngineResult<GuestPropertyRecord>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property value is not NUL terminated at its serial length");
    }
    for (std::size_t index = 0U; index < value_length; ++index) {
        if (image[value_offset + index] == 0U) {
            return EngineResult<GuestPropertyRecord>::failure(
                EngineErrorCode::InvalidArgument,
                "Bionic property value contains an embedded NUL");
        }
    }

    const std::size_t name_offset = info_offset + kPropertyInfoFixedBytes;
    const std::size_t available_name_bytes = data_end - name_offset;
    const auto name_end = std::find(
        image.begin() + static_cast<std::ptrdiff_t>(name_offset),
        image.begin() + static_cast<std::ptrdiff_t>(data_end),
        static_cast<std::uint8_t>(0U));
    if (name_end == image.begin() +
            static_cast<std::ptrdiff_t>(data_end)) {
        return EngineResult<GuestPropertyRecord>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property info name is not NUL terminated");
    }
    const std::size_t name_length = static_cast<std::size_t>(
        std::distance(
            image.begin() + static_cast<std::ptrdiff_t>(name_offset),
            name_end));
    if (name_length == 0U ||
        name_length > options.maximum_name_bytes ||
        name_length != expected_name.size() ||
        available_name_bytes < name_length + 1U) {
        return EngineResult<GuestPropertyRecord>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property info name length does not match its trie path");
    }

    const std::string stored_name(
        reinterpret_cast<const char*>(image.data() + name_offset),
        name_length);
    if (stored_name != expected_name) {
        return EngineResult<GuestPropertyRecord>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property info name disagrees with its trie path");
    }

    GuestPropertyRecord record;
    record.name = stored_name;
    record.value.assign(
        reinterpret_cast<const char*>(image.data() + value_offset),
        value_length);
    return EngineResult<GuestPropertyRecord>::success(std::move(record));
}

struct PendingNode final {
    std::uint32_t offset{0U};
    std::string prefix;
    std::string lower_bound;
    std::string upper_bound;
    bool has_lower_bound{false};
    bool has_upper_bound{false};
};

}  // namespace

EngineResult<GuestPropertyAreaImage> GuestPropertyAreaImage::parse(
    std::vector<std::uint8_t> image,
    GuestPropertyAreaImageOptions options) {
    if (options.maximum_image_bytes < kAreaHeaderBytes ||
        options.maximum_properties == 0U ||
        options.maximum_trie_nodes == 0U ||
        options.maximum_name_bytes == 0U ||
        options.maximum_value_bytes == 0U ||
        options.maximum_value_bytes >= kPropertyValueBytes) {
        return EngineResult<GuestPropertyAreaImage>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property image parser limits are invalid");
    }
    if (image.size() < kAreaHeaderBytes ||
        image.size() > options.maximum_image_bytes) {
        return EngineResult<GuestPropertyAreaImage>::failure(
            EngineErrorCode::ResourceExhausted,
            "Bionic property area image size is outside configured bounds");
    }

    const std::uint32_t bytes_used = read_u32(image, 0U);
    const std::uint32_t area_serial = read_u32(image, 4U);
    const std::uint32_t magic = read_u32(image, 8U);
    const std::uint32_t version = read_u32(image, 12U);
    if (magic != kPropertyAreaMagic || version != kPropertyAreaVersion) {
        return EngineResult<GuestPropertyAreaImage>::failure(
            EngineErrorCode::InvalidArgument,
            "unsupported Bionic property area magic or version");
    }

    const std::size_t data_capacity = image.size() - kAreaHeaderBytes;
    if (bytes_used < kTrieNodeFixedBytes ||
        static_cast<std::size_t>(bytes_used) > data_capacity ||
        (bytes_used % alignof(std::uint32_t)) != 0U) {
        return EngineResult<GuestPropertyAreaImage>::failure(
            EngineErrorCode::InvalidArgument,
            "Bionic property area bytes_used is invalid");
    }

    try {
        const std::size_t data_begin = kAreaHeaderBytes;
        const std::size_t data_end =
            data_begin + static_cast<std::size_t>(bytes_used);
        const auto root_result = read_trie_node(
            image, data_begin, data_end, 0U, options, true);
        if (!root_result.ok()) {
            return EngineResult<GuestPropertyAreaImage>::failure(
                root_result.error.code, root_result.error.message);
        }

        std::vector<PendingNode> pending;
        pending.push_back(PendingNode{0U, {}, {}, {}, false, false});
        std::set<std::uint32_t> visited_offsets;
        std::set<std::uint32_t> property_offsets;
        std::set<std::string> property_names;
        GuestPropertyAreaImage parsed;

        while (!pending.empty()) {
            PendingNode item = std::move(pending.back());
            pending.pop_back();
            if (visited_offsets.size() >= options.maximum_trie_nodes) {
                return EngineResult<GuestPropertyAreaImage>::failure(
                    EngineErrorCode::ResourceExhausted,
                    "Bionic property trie node count exceeds configured limit");
            }
            if (!visited_offsets.insert(item.offset).second) {
                return EngineResult<GuestPropertyAreaImage>::failure(
                    EngineErrorCode::InvalidArgument,
                    "Bionic property trie contains a cycle or shared node");
            }

            const auto node_result = read_trie_node(
                image, data_begin, data_end, item.offset, options,
                item.offset == 0U);
            if (!node_result.ok()) {
                return EngineResult<GuestPropertyAreaImage>::failure(
                    node_result.error.code, node_result.error.message);
            }
            const TrieNode& node = node_result.value;

            if (item.offset != 0U) {
                if ((item.has_lower_bound &&
                     compare_segments(node.segment, item.lower_bound) <= 0) ||
                    (item.has_upper_bound &&
                     compare_segments(node.segment, item.upper_bound) >= 0)) {
                    return EngineResult<GuestPropertyAreaImage>::failure(
                        EngineErrorCode::InvalidArgument,
                        "Bionic property trie BST ordering is invalid");
                }
            }

            std::string full_name = item.prefix;
            if (!node.segment.empty()) {
                if (!full_name.empty()) {
                    full_name.push_back('.');
                }
                full_name.append(node.segment);
                if (full_name.size() > options.maximum_name_bytes) {
                    return EngineResult<GuestPropertyAreaImage>::failure(
                        EngineErrorCode::ResourceExhausted,
                        "Bionic property name exceeds configured limit");
                }
            }

            if (node.property_offset != 0U) {
                if (full_name.empty() ||
                    !property_offsets.insert(node.property_offset).second) {
                    return EngineResult<GuestPropertyAreaImage>::failure(
                        EngineErrorCode::InvalidArgument,
                        "Bionic property trie contains an invalid property reference");
                }
                const auto property_result = read_property_info(
                    image, data_begin, data_end, node.property_offset,
                    full_name, options);
                if (!property_result.ok()) {
                    return EngineResult<GuestPropertyAreaImage>::failure(
                        property_result.error.code,
                        property_result.error.message);
                }
                if (!property_names.insert(property_result.value.name).second) {
                    return EngineResult<GuestPropertyAreaImage>::failure(
                        EngineErrorCode::InvalidArgument,
                        "Bionic property area contains duplicate property names");
                }
                if (parsed.properties_.size() >= options.maximum_properties) {
                    return EngineResult<GuestPropertyAreaImage>::failure(
                        EngineErrorCode::ResourceExhausted,
                        "Bionic property count exceeds configured limit");
                }
                parsed.properties_.push_back(property_result.value);
            }

            if (node.left_offset != 0U) {
                pending.push_back(PendingNode{
                    node.left_offset, item.prefix, item.lower_bound,
                    node.segment, item.has_lower_bound, true});
            }
            if (node.right_offset != 0U) {
                pending.push_back(PendingNode{
                    node.right_offset, item.prefix, node.segment,
                    item.upper_bound, true, item.has_upper_bound});
            }
            if (node.children_offset != 0U) {
                pending.push_back(PendingNode{
                    node.children_offset, full_name, {}, {}, false, false});
            }
        }

        std::sort(
            parsed.properties_.begin(), parsed.properties_.end(),
            [](const GuestPropertyRecord& left,
               const GuestPropertyRecord& right) {
                return left.name < right.name;
            });
        parsed.area_serial_ = area_serial;
        parsed.bytes_used_ = bytes_used;
        return EngineResult<GuestPropertyAreaImage>::success(
            std::move(parsed));
    } catch (const std::bad_alloc&) {
        return EngineResult<GuestPropertyAreaImage>::failure(
            EngineErrorCode::ResourceExhausted,
            "allocation failed while parsing Bionic property area image");
    }
}

EngineResult<std::string> GuestPropertyAreaImage::read_property(
    const std::string& name,
    const std::size_t maximum_value_bytes) const {
    const auto found = std::lower_bound(
        properties_.begin(), properties_.end(), name,
        [](const GuestPropertyRecord& property, const std::string& key) {
            return property.name < key;
        });
    if (found == properties_.end() || found->name != name) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::FileNotFound,
            "Guest property does not exist: " + name);
    }
    if (found->value.size() > maximum_value_bytes) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::ResourceExhausted,
            "Guest property value exceeds caller byte limit");
    }
    return EngineResult<std::string>::success(found->value);
}

const std::vector<GuestPropertyRecord>&
GuestPropertyAreaImage::properties() const noexcept {
    return properties_;
}

std::uint32_t GuestPropertyAreaImage::area_serial() const noexcept {
    return area_serial_;
}

std::uint32_t GuestPropertyAreaImage::bytes_used() const noexcept {
    return bytes_used_;
}

}  // namespace zerodroid::userspace
