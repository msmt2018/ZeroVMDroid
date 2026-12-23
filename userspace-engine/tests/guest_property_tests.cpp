#include "zerodroid/userspace_engine/guest_property_area.h"

#include <cassert>
#include <cstddef>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace zerodroid::userspace;

namespace {

void test_initialization_and_read() {
    GuestPropertyArea area;
    const auto sdk = area.set_property("ro.build.version.sdk", "35");
    const auto vndk = area.set_property("ro.vndk.version", "34");
    const auto locale = area.set_property("persist.sys.locale", "en-GB");
    assert(sdk.ok() && sdk.value == 1U);
    assert(vndk.ok() && vndk.value == 2U);
    assert(locale.ok() && locale.value == 3U);

    const auto read_sdk = area.read_property("ro.build.version.sdk", 2U);
    assert(!read_sdk.ok());
    assert(read_sdk.error.code == EngineErrorCode::ResourceExhausted);

    const auto read_vndk = area.read_property("ro.vndk.version", 16U);
    assert(read_vndk.ok() && read_vndk.value == "34");

    const auto missing = area.read_property("ro.unknown", 16U);
    assert(!missing.ok());
    assert(missing.error.code == EngineErrorCode::FileNotFound);

    const auto invalid_name = area.read_property("ro..invalid", 16U);
    assert(!invalid_name.ok());
    assert(invalid_name.error.code == EngineErrorCode::InvalidArgument);

    assert(area.property_count() == 3U);
    assert(area.serial() == 3U);
    assert(area.used_bytes() > 0U);
}

void test_atomic_batch_and_read_only_properties() {
    GuestPropertyAreaOptions options;
    options.maximum_properties = 4U;
    options.maximum_total_bytes = 256U;
    GuestPropertyArea area(options);

    const auto initial = area.set_properties({
        {"ro.build.version.sdk", "35"},
        {"persist.sys.locale", "en-GB"}
    });
    assert(initial.ok() && initial.value == 1U);

    const auto rejected_read_only = area.set_properties({
        {"persist.sys.locale", "fr-FR"},
        {"ro.build.version.sdk", "36"}
    });
    assert(!rejected_read_only.ok());
    assert(rejected_read_only.error.code == EngineErrorCode::InvalidState);
    const auto locale = area.read_property("persist.sys.locale", 16U);
    assert(locale.ok() && locale.value == "en-GB");
    assert(area.serial() == 1U);

    const auto rejected_duplicate = area.set_properties({
        {"persist.sys.locale", "fr-FR"},
        {"persist.sys.locale", "de-DE"}
    });
    assert(!rejected_duplicate.ok());
    assert(rejected_duplicate.error.code == EngineErrorCode::InvalidArgument);
    assert(area.serial() == 1U);

    const auto valid_batch = area.set_properties({
        {"persist.sys.timezone", "Europe/London"},
        {"debug.zerodroid.trace", "0"}
    });
    assert(valid_batch.ok() && valid_batch.value == 2U);
    assert(area.property_count() == 4U);

    const auto over_capacity = area.set_property("debug.extra", "1");
    assert(!over_capacity.ok());
    assert(over_capacity.error.code == EngineErrorCode::ResourceExhausted);
    assert(area.serial() == 2U);
}

void test_value_and_area_limits() {
    GuestPropertyAreaOptions options;
    options.maximum_properties = 2U;
    options.maximum_total_bytes = 30U;
    options.maximum_name_bytes = 20U;
    options.maximum_value_bytes = 8U;
    GuestPropertyArea area(options);

    const auto too_long_value = area.set_property("debug.value", "123456789");
    assert(!too_long_value.ok());
    assert(too_long_value.error.code == EngineErrorCode::InvalidArgument);

    const auto embedded_nul = area.set_property(
        "debug.value", std::string("a\0b", 3U));
    assert(!embedded_nul.ok());
    assert(embedded_nul.error.code == EngineErrorCode::InvalidArgument);

    const auto too_long_name = area.set_property(
        "debug.property.name.too.long", "x");
    assert(!too_long_name.ok());
    assert(too_long_name.error.code == EngineErrorCode::InvalidArgument);

    const auto first = area.set_property("debug.a", "12345678");
    assert(first.ok());
    const auto too_many_bytes = area.set_property("debug.b", "12345678");
    assert(!too_many_bytes.ok());
    assert(too_many_bytes.error.code == EngineErrorCode::ResourceExhausted);
    assert(area.property_count() == 1U);
    assert(area.serial() == 1U);
}

void test_snapshot_consistency_and_instance_isolation() {
    GuestPropertyArea first;
    GuestPropertyArea second;

    assert(first.set_properties({
        {"ro.build.version.sdk", "35"},
        {"ro.vndk.version", "34"}
    }).ok());
    assert(second.set_property("ro.build.version.sdk", "33").ok());

    const GuestPropertySnapshot first_snapshot = first.snapshot();
    const GuestPropertySnapshot second_snapshot = second.snapshot();
    assert(first_snapshot.serial == 1U);
    assert(first_snapshot.properties.size() == 2U);
    assert(second_snapshot.serial == 1U);
    assert(second_snapshot.properties.size() == 1U);

    const auto first_vndk = first.read_property("ro.vndk.version", 16U);
    const auto second_vndk = second.read_property("ro.vndk.version", 16U);
    assert(first_vndk.ok() && first_vndk.value == "34");
    assert(!second_vndk.ok());
    assert(second_vndk.error.code == EngineErrorCode::FileNotFound);
}

void test_concurrent_writers_and_snapshots() {
    GuestPropertyArea area;
    constexpr std::size_t kWriterCount = 4U;
    constexpr std::size_t kPropertiesPerWriter = 40U;
    std::vector<std::thread> writers;
    writers.reserve(kWriterCount);

    for (std::size_t writer = 0U; writer < kWriterCount; ++writer) {
        writers.emplace_back([&area, writer]() {
            for (std::size_t index = 0U;
                 index < kPropertiesPerWriter; ++index) {
                const std::string name =
                    "debug.writer" + std::to_string(writer) +
                    ".property" + std::to_string(index);
                const std::string value = std::to_string(index);
                const auto result = area.set_property(name, value);
                assert(result.ok());
            }
        });
    }

    for (std::thread& writer : writers) {
        writer.join();
    }

    const GuestPropertySnapshot snapshot = area.snapshot();
    assert(snapshot.properties.size() ==
        kWriterCount * kPropertiesPerWriter);
    assert(snapshot.serial ==
        kWriterCount * kPropertiesPerWriter);
    for (std::size_t writer = 0U; writer < kWriterCount; ++writer) {
        const std::string name =
            "debug.writer" + std::to_string(writer) + ".property39";
        const auto value = area.read_property(name, 8U);
        assert(value.ok() && value.value == "39");
    }
}

}  // namespace

int main() {
    test_initialization_and_read();
    test_atomic_batch_and_read_only_properties();
    test_value_and_area_limits();
    test_snapshot_consistency_and_instance_isolation();
    test_concurrent_writers_and_snapshots();
    return 0;
}
