#include "zerodroid/userspace_engine/guest_property_area_image_builder.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace zerodroid::userspace {
namespace {

constexpr std::size_t kHeaderBytes = 128U;
constexpr std::size_t kNodeFixedBytes = 20U;
constexpr std::size_t kPropertyFixedBytes = 96U;
constexpr std::size_t kDirtyBackupBytes = 92U;
constexpr std::size_t kPropertyValueBytes = 92U;
constexpr std::uint32_t kMagic = 0x504f5250U;
constexpr std::uint32_t kVersion = 0xfc6ed0abU;

struct SegmentLess final {
    bool operator()(const std::string& left, const std::string& right) const noexcept {
        if (left.size() != right.size()) {
            return left.size() < right.size();
        }
        return left < right;
    }
};

struct TrieNode final {
    std::string segment;
    std::map<std::string, std::unique_ptr<TrieNode>, SegmentLess> children;
    const GuestPropertyRecord* property{nullptr};
};

struct EncodedNode final {
    const TrieNode* source{nullptr};
    std::uint32_t offset{0U};
    std::uint32_t property_offset{0U};
    std::uint32_t left_offset{0U};
    std::uint32_t right_offset{0U};
    std::uint32_t children_offset{0U};
};

bool valid_segment(const std::string& segment) noexcept {
    if (segment.empty()) {
        return false;
    }
    for (const unsigned char c : segment) {
        const bool valid =
            (c >= static_cast<unsigned char>('a') && c <= static_cast<unsigned char>('z')) ||
            (c >= static_cast<unsigned char>('A') && c <= static_cast<unsigned char>('Z')) ||
            (c >= static_cast<unsigned char>('0') && c <= static_cast<unsigned char>('9')) ||
            c == static_cast<unsigned char>('_') || c == static_cast<unsigned char>('-');
        if (!valid) {
            return false;
        }
    }
    return true;
}

bool valid_property_name(const std::string& name, std::size_t maximum) noexcept {
    if (name.empty() || name.size() > maximum || name.front() == '.' ||
        name.back() == '.' || name.find("..") != std::string::npos) {
        return false;
    }
    std::size_t begin = 0U;
    while (begin < name.size()) {
        const std::size_t end = name.find('.', begin);
        const std::string segment = name.substr(
            begin, end == std::string::npos ? std::string::npos : end - begin);
        if (!valid_segment(segment)) {
            return false;
        }
        if (end == std::string::npos) {
            break;
        }
        begin = end + 1U;
    }
    return true;
}

bool align_four(std::size_t value, std::size_t& result) noexcept {
    if (value > std::numeric_limits<std::size_t>::max() - 3U) {
        return false;
    }
    result = (value + 3U) & ~static_cast<std::size_t>(3U);
    return true;
}

bool append_size(std::size_t& cursor, std::size_t amount) noexcept {
    if (amount > std::numeric_limits<std::size_t>::max() - cursor) {
        return false;
    }
    cursor += amount;
    return true;
}

void write_u32(std::vector<std::uint8_t>& bytes, std::size_t offset,
               std::uint32_t value) noexcept {
    bytes[offset] = static_cast<std::uint8_t>(value & 0xffU);
    bytes[offset + 1U] = static_cast<std::uint8_t>((value >> 8U) & 0xffU);
    bytes[offset + 2U] = static_cast<std::uint8_t>((value >> 16U) & 0xffU);
    bytes[offset + 3U] = static_cast<std::uint8_t>((value >> 24U) & 0xffU);
}

std::uint32_t to_offset(std::size_t value) noexcept {
    return static_cast<std::uint32_t>(value);
}

EngineResult<std::uint32_t> encode_sibling_tree(
    const std::vector<const TrieNode*>& siblings,
    std::size_t first,
    std::size_t last,
    std::vector<EncodedNode>& encoded,
    std::size_t& cursor,
    const GuestPropertyAreaImageBuilderOptions& options) {
    if (first >= last) {
        return EngineResult<std::uint32_t>::success(0U);
    }
    const std::size_t middle = first + (last - first) / 2U;
    const TrieNode* node = siblings[middle];
    std::size_t aligned = 0U;
    if (!align_four(cursor, aligned)) {
        return EngineResult<std::uint32_t>::failure(
            EngineErrorCode::ResourceExhausted, "property image offset overflow");
    }
    cursor = aligned;
    const std::size_t node_offset = cursor;
    if (node_offset > std::numeric_limits<std::uint32_t>::max() ||
        !append_size(cursor, kNodeFixedBytes + node->segment.size() + 1U)) {
        return EngineResult<std::uint32_t>::failure(
            EngineErrorCode::ResourceExhausted, "property trie exceeds offset range");
    }
    EncodedNode current;
    current.source = node;
    current.offset = to_offset(node_offset);
    encoded.push_back(current);
    const std::size_t encoded_index = encoded.size() - 1U;

    auto left = encode_sibling_tree(
        siblings, first, middle, encoded, cursor, options);
    if (!left.ok()) {
        return left;
    }
    auto right = encode_sibling_tree(
        siblings, middle + 1U, last, encoded, cursor, options);
    if (!right.ok()) {
        return right;
    }
    encoded[encoded_index].left_offset = left.value;
    encoded[encoded_index].right_offset = right.value;

    if (!node->children.empty()) {
        std::vector<const TrieNode*> children;
        children.reserve(node->children.size());
        for (const auto& child : node->children) {
            children.push_back(child.second.get());
        }
        auto child_root = encode_sibling_tree(
            children, 0U, children.size(), encoded, cursor, options);
        if (!child_root.ok()) {
            return child_root;
        }
        encoded[encoded_index].children_offset = child_root.value;
    }

    if (node->property != nullptr) {
        if (!align_four(cursor, aligned)) {
            return EngineResult<std::uint32_t>::failure(
                EngineErrorCode::ResourceExhausted, "property info offset overflow");
        }
        cursor = aligned;
        const std::size_t property_offset = cursor;
        if (property_offset == 0U ||
            property_offset > std::numeric_limits<std::uint32_t>::max() ||
            !append_size(cursor, kPropertyFixedBytes + node->property->name.size() + 1U)) {
            return EngineResult<std::uint32_t>::failure(
                EngineErrorCode::ResourceExhausted, "property info exceeds offset range");
        }
        encoded[encoded_index].property_offset = to_offset(property_offset);
    }
    (void)options;
    return EngineResult<std::uint32_t>::success(encoded[encoded_index].offset);
}

}  // namespace

EngineResult<std::vector<std::uint8_t>> GuestPropertyAreaImageBuilder::build(
    const GuestPropertySnapshot& snapshot,
    GuestPropertyAreaImageBuilderOptions options) {
    if (options.maximum_image_bytes < kHeaderBytes + kNodeFixedBytes + kDirtyBackupBytes ||
        options.area_size_bytes < kHeaderBytes + kNodeFixedBytes + kDirtyBackupBytes ||
        options.area_size_bytes > options.maximum_image_bytes ||
        options.maximum_properties == 0U || options.maximum_name_bytes == 0U ||
        options.maximum_value_bytes == 0U ||
        options.maximum_value_bytes >= kPropertyValueBytes ||
        snapshot.properties.size() > options.maximum_properties) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::InvalidArgument, "property image builder limits are invalid");
    }

    try {
        TrieNode root;
        std::map<std::string, const GuestPropertyRecord*> records;
        for (const GuestPropertyRecord& property : snapshot.properties) {
            if (!valid_property_name(property.name, options.maximum_name_bytes) ||
                property.value.size() > options.maximum_value_bytes ||
                property.value.size() >= kPropertyValueBytes ||
                property.value.find('\0') != std::string::npos ||
                !records.emplace(property.name, &property).second) {
                return EngineResult<std::vector<std::uint8_t>>::failure(
                    EngineErrorCode::InvalidArgument,
                    "property snapshot contains invalid or duplicate records");
            }
            TrieNode* current = &root;
            std::size_t begin = 0U;
            while (begin < property.name.size()) {
                const std::size_t end = property.name.find('.', begin);
                const std::string segment = property.name.substr(
                    begin, end == std::string::npos ? std::string::npos : end - begin);
                auto& child = current->children[segment];
                if (!child) {
                    child = std::make_unique<TrieNode>();
                    child->segment = segment;
                }
                current = child.get();
                if (end == std::string::npos) {
                    break;
                }
                begin = end + 1U;
            }
            current->property = &property;
        }

        std::vector<EncodedNode> encoded;
        std::size_t cursor = kNodeFixedBytes + kDirtyBackupBytes;
        std::vector<const TrieNode*> root_children;
        root_children.reserve(root.children.size());
        for (const auto& child : root.children) {
            root_children.push_back(child.second.get());
        }
        auto root_offset = encode_sibling_tree(
            root_children, 0U, root_children.size(), encoded, cursor, options);
        if (!root_offset.ok()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                root_offset.error.code, root_offset.error.message);
        }
        std::size_t aligned_cursor = 0U;
        if (!align_four(cursor, aligned_cursor)) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::ResourceExhausted, "property image size overflow");
        }
        cursor = aligned_cursor;
        if (cursor > std::numeric_limits<std::uint32_t>::max() ||
            cursor > options.area_size_bytes - kHeaderBytes) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::ResourceExhausted, "property image exceeds configured limit");
        }

        std::vector<std::uint8_t> image(options.area_size_bytes, 0U);
        write_u32(image, 0U, to_offset(cursor));
        write_u32(image, 4U, static_cast<std::uint32_t>(snapshot.serial & 0xffffffffU));
        write_u32(image, 8U, kMagic);
        write_u32(image, 12U, kVersion);
        // The root trie node occupies data offset zero. Its children pointer
        // is the final uint32 field in the 20-byte node header.
        write_u32(image, kHeaderBytes + 16U, root_offset.value);

        for (const EncodedNode& node : encoded) {
            const std::size_t offset = kHeaderBytes + node.offset;
            write_u32(image, offset, static_cast<std::uint32_t>(node.source->segment.size()));
            write_u32(image, offset + 4U, node.property_offset);
            write_u32(image, offset + 8U, node.left_offset);
            write_u32(image, offset + 12U, node.right_offset);
            write_u32(image, offset + 16U, node.children_offset);
            std::memcpy(image.data() + offset + kNodeFixedBytes,
                        node.source->segment.data(), node.source->segment.size());
        }

        for (const EncodedNode& node : encoded) {
            if (node.property_offset == 0U) {
                continue;
            }
            const GuestPropertyRecord& property = *node.source->property;
            const std::size_t offset = kHeaderBytes + node.property_offset;
            const std::uint32_t serial =
                static_cast<std::uint32_t>(property.value.size() << 24U);
            write_u32(image, offset, serial);
            std::memcpy(image.data() + offset + 4U,
                        property.value.data(), property.value.size());
            std::memcpy(image.data() + offset + kPropertyFixedBytes,
                        property.name.data(), property.name.size());
        }

        return EngineResult<std::vector<std::uint8_t>>::success(std::move(image));
    } catch (const std::bad_alloc&) {
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::ResourceExhausted, "allocation failed building property image");
    }
}

}  // namespace zerodroid::userspace
