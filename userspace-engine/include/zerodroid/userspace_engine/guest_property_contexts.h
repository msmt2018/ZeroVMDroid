#pragma once

#include "zerodroid/userspace_engine/engine_types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zerodroid::userspace {

enum class GuestPropertyContextMatch : std::uint8_t {
    Exact,
    Prefix
};

enum class GuestPropertyValueType : std::uint8_t {
    String,
    Boolean,
    Integer,
    UnsignedInteger,
    Double,
    Size,
    Enum
};

struct GuestPropertyContextEntry final {
    std::string property_name;
    std::string security_context;
    GuestPropertyContextMatch match{GuestPropertyContextMatch::Prefix};
    std::optional<GuestPropertyValueType> value_type;
};

enum class GuestPropertyContextPartition : std::uint8_t {
    Platform,
    Apex,
    SystemExt,
    Vendor,
    Product,
    Odm
};

struct GuestPropertyContextPartitionFile final {
    GuestPropertyContextPartition partition{GuestPropertyContextPartition::Platform};
    std::string_view contents;
};

struct GuestPropertyContextParserOptions final {
    std::size_t maximum_file_bytes{1024U * 1024U};
    std::size_t maximum_entries{16384U};
    std::size_t maximum_line_bytes{4096U};
    std::size_t maximum_property_name_bytes{96U};
    std::size_t maximum_context_bytes{256U};
};

// Immutable parsed property-to-SELinux-context mapping. This resolves labels
// and validates declared value types; it does not enforce SELinux policy.
class GuestPropertyContexts final {
public:
    GuestPropertyContexts() = default;

    [[nodiscard]] static EngineResult<GuestPropertyContexts> parse(
        std::string_view contents,
        GuestPropertyContextParserOptions options = {});

    // Merges partition files in AOSP init order. Duplicate exact/prefix keys
    // are rejected, matching the property-info trie builder's collision rule.
    [[nodiscard]] static EngineResult<GuestPropertyContexts> parse_partitions(
        const std::vector<GuestPropertyContextPartitionFile>& partition_files,
        GuestPropertyContextParserOptions options = {});

    [[nodiscard]] EngineResult<GuestPropertyContextEntry> resolve(
        const std::string& property_name) const;

    [[nodiscard]] EngineResult<bool> validate_value(
        const std::string& property_name,
        const std::string& value) const;

    [[nodiscard]] const std::vector<GuestPropertyContextEntry>& entries() const noexcept;

private:
    explicit GuestPropertyContexts(std::vector<GuestPropertyContextEntry> entries);

    std::vector<GuestPropertyContextEntry> entries_;
};

}  // namespace zerodroid::userspace
