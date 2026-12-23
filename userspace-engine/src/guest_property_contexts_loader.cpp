#include "zerodroid/userspace_engine/guest_property_contexts_loader.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace zerodroid::userspace {
namespace {

struct PartitionSource final {
    GuestPropertyContextPartition partition;
    const char* guest_path;
    bool required;
};

constexpr std::array<PartitionSource, 6U> kPartitionSources{{
    {GuestPropertyContextPartition::Platform,
     "/system/etc/selinux/plat_property_contexts", true},
    {GuestPropertyContextPartition::Apex,
     "/dev/selinux/apex_property_contexts", false},
    {GuestPropertyContextPartition::SystemExt,
     "/system_ext/etc/selinux/system_ext_property_contexts", false},
    {GuestPropertyContextPartition::Vendor,
     "/vendor/etc/selinux/vendor_property_contexts", false},
    {GuestPropertyContextPartition::Product,
     "/product/etc/selinux/product_property_contexts", false},
    {GuestPropertyContextPartition::Odm,
     "/odm/etc/selinux/odm_property_contexts", false}
}};

}  // namespace

EngineResult<GuestPropertyContexts> GuestPropertyContextsLoader::load(
    const GuestFileReader& reader,
    const GuestPropertyContextsLoaderOptions options) {
    if (options.maximum_partition_file_bytes == 0U ||
        options.parser_options.maximum_file_bytes == 0U ||
        options.parser_options.maximum_entries == 0U ||
        options.parser_options.maximum_line_bytes == 0U ||
        options.parser_options.maximum_property_name_bytes == 0U ||
        options.parser_options.maximum_context_bytes == 0U) {
        return EngineResult<GuestPropertyContexts>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property_contexts loader limits must be nonzero");
    }

    const std::size_t per_file_limit =
        options.maximum_partition_file_bytes <
                options.parser_options.maximum_file_bytes
            ? options.maximum_partition_file_bytes
            : options.parser_options.maximum_file_bytes;

    std::array<std::string, kPartitionSources.size()> owned_contents{};
    std::array<bool, kPartitionSources.size()> present{};
    std::size_t aggregate_bytes = 0U;

    for (std::size_t index = 0U; index < kPartitionSources.size(); ++index) {
        const PartitionSource& source = kPartitionSources[index];
        auto file = reader.read_file(source.guest_path, per_file_limit);
        if (!file.ok()) {
            if (file.error.code == EngineErrorCode::FileNotFound &&
                !source.required) {
                continue;
            }
            const std::string message = source.required
                ? "failed to read required Guest platform property_contexts: "
                : "failed to read optional Guest property_contexts partition: ";
            return EngineResult<GuestPropertyContexts>::failure(
                file.error.code, message + file.error.message);
        }

        if (file.value.size() > per_file_limit) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::ResourceExhausted,
                std::string("Guest property_contexts reader exceeded byte limit: ") +
                    source.guest_path);
        }
        if (file.value.size() >
            options.parser_options.maximum_file_bytes - aggregate_bytes) {
            return EngineResult<GuestPropertyContexts>::failure(
                EngineErrorCode::ResourceExhausted,
                "Guest property_contexts partition aggregate exceeds byte limit");
        }

        std::string& contents = owned_contents[index];
        if (!file.value.empty()) {
            contents.assign(
                reinterpret_cast<const char*>(file.value.data()),
                file.value.size());
        }
        aggregate_bytes += contents.size();
        present[index] = true;
    }

    std::vector<GuestPropertyContextPartitionFile> partition_files;
    partition_files.reserve(kPartitionSources.size());
    for (std::size_t index = 0U; index < kPartitionSources.size(); ++index) {
        if (!present[index]) {
            continue;
        }
        partition_files.push_back(GuestPropertyContextPartitionFile{
            kPartitionSources[index].partition,
            std::string_view(owned_contents[index])});
    }

    if (partition_files.empty()) {
        return EngineResult<GuestPropertyContexts>::failure(
            EngineErrorCode::FileNotFound,
            "required Guest platform property_contexts file is missing");
    }

    auto parsed = GuestPropertyContexts::parse_partitions(
        partition_files, options.parser_options);
    if (!parsed.ok()) {
        return EngineResult<GuestPropertyContexts>::failure(
            parsed.error.code,
            "failed to parse Guest property_contexts partitions: " +
                parsed.error.message);
    }
    return parsed;
}

}  // namespace zerodroid::userspace
