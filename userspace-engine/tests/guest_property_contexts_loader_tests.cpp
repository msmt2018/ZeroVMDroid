#include "zerodroid/userspace_engine/guest_property_contexts_loader.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #condition); std::abort(); } } while (false)

using namespace zerodroid::userspace;

class FakeGuestFileReader final : public GuestFileReader {
public:
    std::map<std::string, std::string> files;
    std::map<std::string, EngineError> errors;
    mutable std::vector<std::pair<std::string, std::size_t>> reads;

    [[nodiscard]] EngineResult<std::vector<std::uint8_t>> read_file(
        const std::string& absolute_guest_path,
        const std::size_t maximum_bytes) const override {
        reads.emplace_back(absolute_guest_path, maximum_bytes);
        const auto error = errors.find(absolute_guest_path);
        if (error != errors.end()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                error->second.code, error->second.message);
        }
        const auto found = files.find(absolute_guest_path);
        if (found == files.end()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::FileNotFound, "not found");
        }
        return EngineResult<std::vector<std::uint8_t>>::success(
            std::vector<std::uint8_t>(found->second.begin(), found->second.end()));
    }
};

constexpr const char* kPlatformPath =
    "/system/etc/selinux/plat_property_contexts";
constexpr const char* kApexPath = "/dev/selinux/apex_property_contexts";
constexpr const char* kVendorPath =
    "/vendor/etc/selinux/vendor_property_contexts";

void test_loads_required_and_available_optional_partitions_in_order() {
    FakeGuestFileReader reader;
    reader.files.emplace(
        kPlatformPath, "platform. u:object_r:platform_prop:s0\n");
    reader.files.emplace(
        kVendorPath, "vendor. u:object_r:vendor_prop:s0 prefix string\n");

    const auto loaded = GuestPropertyContextsLoader::load(reader);
    CHECK(loaded.ok());
    CHECK(loaded.value.entries().size() == 2U);
    CHECK(loaded.value.entries()[0U].property_name == "platform.");
    CHECK(loaded.value.entries()[1U].property_name == "vendor.");
    CHECK(loaded.value.resolve("platform.name").ok());
    CHECK(loaded.value.resolve("vendor.name").ok());
    CHECK(reader.reads.size() == 6U);
    for (const auto& request : reader.reads) {
        CHECK(request.second == 1024U * 1024U);
    }
}

void test_missing_optional_partitions_are_ignored() {
    FakeGuestFileReader reader;
    reader.files.emplace(
        kPlatformPath, "platform. u:object_r:platform_prop:s0\n");
    const auto loaded = GuestPropertyContextsLoader::load(reader);
    CHECK(loaded.ok());
    CHECK(loaded.value.entries().size() == 1U);
}

void test_missing_required_platform_file_fails() {
    FakeGuestFileReader reader;
    const auto loaded = GuestPropertyContextsLoader::load(reader);
    CHECK(!loaded.ok());
    CHECK(loaded.error.code == EngineErrorCode::FileNotFound);
}

void test_non_missing_io_errors_are_not_treated_as_optional() {
    FakeGuestFileReader reader;
    reader.files.emplace(
        kPlatformPath, "platform. u:object_r:platform_prop:s0\n");
    reader.errors.emplace(
        kVendorPath,
        EngineError{EngineErrorCode::IoError, "simulated read failure"});
    const auto loaded = GuestPropertyContextsLoader::load(reader);
    CHECK(!loaded.ok());
    CHECK(loaded.error.code == EngineErrorCode::IoError);
}

void test_reader_cannot_exceed_requested_file_limit() {
    FakeGuestFileReader reader;
    reader.files.emplace(
        kPlatformPath, "platform. u:object_r:platform_prop:s0\n");
    GuestPropertyContextsLoaderOptions options{};
    options.maximum_partition_file_bytes = 8U;
    options.parser_options.maximum_file_bytes = 64U;

    const auto loaded = GuestPropertyContextsLoader::load(reader, options);
    CHECK(!loaded.ok());
    CHECK(loaded.error.code == EngineErrorCode::ResourceExhausted);
    CHECK(reader.reads.front().second == 8U);
}

void test_aggregate_limit_and_duplicate_partition_rules_fail() {
    FakeGuestFileReader aggregate_reader;
    aggregate_reader.files.emplace(
        kPlatformPath, "platform. u:object_r:platform_prop:s0\n");
    aggregate_reader.files.emplace(
        kVendorPath, "vendor. u:object_r:vendor_prop:s0\n");
    GuestPropertyContextsLoaderOptions options{};
    options.parser_options.maximum_file_bytes = 48U;
    const auto aggregate = GuestPropertyContextsLoader::load(
        aggregate_reader, options);
    CHECK(!aggregate.ok());
    CHECK(aggregate.error.code == EngineErrorCode::ResourceExhausted);

    FakeGuestFileReader duplicate_reader;
    duplicate_reader.files.emplace(
        kPlatformPath, "shared. u:object_r:platform_prop:s0\n");
    duplicate_reader.files.emplace(
        kVendorPath, "shared. u:object_r:vendor_prop:s0\n");
    const auto duplicate = GuestPropertyContextsLoader::load(duplicate_reader);
    CHECK(!duplicate.ok());
    CHECK(duplicate.error.code == EngineErrorCode::InvalidArgument);
}

void test_zero_limits_are_rejected_before_io() {
    FakeGuestFileReader reader;
    GuestPropertyContextsLoaderOptions options{};
    options.maximum_partition_file_bytes = 0U;
    const auto loaded = GuestPropertyContextsLoader::load(reader, options);
    CHECK(!loaded.ok());
    CHECK(loaded.error.code == EngineErrorCode::InvalidArgument);
    CHECK(reader.reads.empty());
}

}  // namespace

int main() {
    test_loads_required_and_available_optional_partitions_in_order();
    test_missing_optional_partitions_are_ignored();
    test_missing_required_platform_file_fails();
    test_non_missing_io_errors_are_not_treated_as_optional();
    test_reader_cannot_exceed_requested_file_limit();
    test_aggregate_limit_and_duplicate_partition_rules_fail();
    test_zero_limits_are_rejected_before_io();
    return 0;
}
