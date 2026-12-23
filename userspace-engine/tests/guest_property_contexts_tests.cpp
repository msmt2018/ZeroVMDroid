#include "zerodroid/userspace_engine/guest_property_contexts.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #condition); std::abort(); } } while (false)

using namespace zerodroid::userspace;

const char* kValidContexts =
    "# Android property contexts fixture\n"
    "debug. u:object_r:debug_prop:s0 string\n"
    "debug.db. u:object_r:debuggerd_prop:s0 prefix\n"
    "ro.build.type u:object_r:build_prop:s0 exact string\n"
    "persist.feature.enabled u:object_r:feature_prop:s0 exact bool\n"
    "persist.feature.count u:object_r:feature_prop:s0 exact int\n"
    "persist.feature.size u:object_r:feature_prop:s0 exact size\n"
    "persist.feature.mode u:object_r:feature_prop:s0 exact enum\n"
    "ctl.interface_restart$android.hardware.dumpstate u:object_r:ctl_prop:s0 exact string\n";

void test_parse_and_precedence() {
    const auto parsed = GuestPropertyContexts::parse(kValidContexts);
    CHECK(parsed.ok());
    CHECK(parsed.value.entries().size() == 8U);

    const auto exact = parsed.value.resolve("ro.build.type");
    CHECK(exact.ok());
    CHECK(exact.value.security_context == "u:object_r:build_prop:s0");

    const auto specific_prefix = parsed.value.resolve("debug.db.uid");
    CHECK(specific_prefix.ok());
    CHECK(specific_prefix.value.security_context == "u:object_r:debuggerd_prop:s0");

    const auto general_prefix = parsed.value.resolve("debug.render.engine");
    CHECK(general_prefix.ok());
    CHECK(general_prefix.value.security_context == "u:object_r:debug_prop:s0");

    CHECK(parsed.value.resolve("ctl.interface_restart$android.hardware.dumpstate").ok());
}

void test_value_types() {
    const auto parsed = GuestPropertyContexts::parse(kValidContexts);
    CHECK(parsed.ok());
    CHECK(parsed.value.validate_value("persist.feature.enabled", "true").ok());
    CHECK(parsed.value.validate_value("persist.feature.enabled", "0").ok());
    CHECK(!parsed.value.validate_value("persist.feature.enabled", "yes").ok());
    CHECK(parsed.value.validate_value("persist.feature.count", "-42").ok());
    CHECK(!parsed.value.validate_value("persist.feature.count", "4.2").ok());
    CHECK(parsed.value.validate_value("persist.feature.size", "4G").ok());
    CHECK(!parsed.value.validate_value("persist.feature.size", "-4").ok());
    CHECK(parsed.value.validate_value("persist.feature.mode", "on").ok());
    CHECK(parsed.value.validate_value("persist.feature.mode", "any_utf8_token").ok());
    CHECK(!parsed.value.validate_value("persist.feature.mode", "two words").ok());
    CHECK(!parsed.value.validate_value("persist.feature.mode", "").ok());
    CHECK(!parsed.value.validate_value("unmapped.property", "x").ok());

    const std::string invalid_utf8("\xC0\xAF", 2U);
    CHECK(!parsed.value.validate_value("debug.value", invalid_utf8).ok());

    const auto mcs_context = GuestPropertyContexts::parse(
        "test. u:object_r:test_prop:s0:c12,c34 string\n");
    CHECK(mcs_context.ok());
    CHECK(mcs_context.value.resolve("test.key").ok());
}

void test_partition_merge_uses_aosp_order_and_rejects_collisions() {
    const std::vector<GuestPropertyContextPartitionFile> files{
        {GuestPropertyContextPartition::Vendor,
         "vendor. u:object_r:vendor_prop:s0 prefix string\\n"},
        {GuestPropertyContextPartition::Platform,
         "platform. u:object_r:platform_prop:s0\\n"},
        {GuestPropertyContextPartition::SystemExt,
         "system_ext. u:object_r:system_ext_prop:s0\\n"}};

    const auto merged = GuestPropertyContexts::parse_partitions(files);
    CHECK(merged.ok());
    CHECK(merged.value.resolve("platform.key").ok());
    CHECK(merged.value.resolve("system_ext.key").ok());
    CHECK(merged.value.resolve("vendor.key").ok());

    const std::vector<GuestPropertyContextPartitionFile> collision{
        {GuestPropertyContextPartition::Platform,
         "shared. u:object_r:platform_prop:s0\\n"},
        {GuestPropertyContextPartition::Vendor,
         "shared. u:object_r:vendor_prop:s0\\n"}};
    CHECK(!GuestPropertyContexts::parse_partitions(collision).ok());

    const std::vector<GuestPropertyContextPartitionFile> duplicate_partition{
        {GuestPropertyContextPartition::Vendor, "vendor. u:object_r:vendor_prop:s0\\n"},
        {GuestPropertyContextPartition::Vendor, "other. u:object_r:other_prop:s0\\n"}};
    CHECK(!GuestPropertyContexts::parse_partitions(duplicate_partition).ok());

    GuestPropertyContextParserOptions small_limits{};
    small_limits.maximum_file_bytes = 8U;
    CHECK(!GuestPropertyContexts::parse_partitions(files, small_limits).ok());
}

void test_rejects_malformed_and_ambiguous_input() {
    const auto unsupported_type = GuestPropertyContexts::parse(
        "debug. u:object_r:debug_prop:s0 unsupported\n");
    CHECK(!unsupported_type.ok());

    const auto duplicate = GuestPropertyContexts::parse(
        "debug. u:object_r:debug_prop:s0\n"
        "debug. u:object_r:other_prop:s0\n");
    CHECK(!duplicate.ok());

    const auto too_many_tokens = GuestPropertyContexts::parse(
        "persist.mode u:object_r:mode_prop:s0 exact enum extra\n");
    CHECK(!too_many_tokens.ok());

    const auto invalid_context = GuestPropertyContexts::parse(
        "debug. invalid_context\n");
    CHECK(!invalid_context.ok());

    GuestPropertyContextParserOptions small_limits{};
    small_limits.maximum_file_bytes = 4U;
    CHECK(!GuestPropertyContexts::parse(kValidContexts, small_limits).ok());
}

}  // namespace

int main() {
    test_parse_and_precedence();
    test_value_types();
    test_partition_merge_uses_aosp_order_and_rejects_collisions();
    test_rejects_malformed_and_ambiguous_input();
    return 0;
}
