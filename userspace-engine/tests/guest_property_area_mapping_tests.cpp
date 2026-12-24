#include "zerodroid/userspace_engine/guest_property_area_image.h"
#include "zerodroid/userspace_engine/guest_property_area_image_builder.h"
#include "zerodroid/userspace_engine/guest_property_area_mapping.h"

#include <cassert>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

using namespace zerodroid::userspace;

namespace {

GuestPropertySnapshot sample_snapshot() {
    GuestPropertySnapshot snapshot;
    snapshot.serial = 42U;
    snapshot.properties = {
        {"ro.build.sdk", "35"},
        {"ro.locale", "en-GB"},
        {"persist.demo.enabled", "true"},
        {"sys.boot_completed", "1"}};
    return snapshot;
}

void test_builder_round_trip() {
    auto built = GuestPropertyAreaImageBuilder::build(sample_snapshot());
    assert(built.ok());
    assert(built.value.size() >= 128U + 20U);

    auto parsed = GuestPropertyAreaImage::parse(built.value);
    assert(parsed.ok());
    assert(parsed.value.area_serial() == 42U);
    assert(parsed.value.properties().size() == 4U);

    const auto sdk = parsed.value.read_property("ro.build.sdk", 16U);
    assert(sdk.ok() && sdk.value == "35");
    const auto enabled = parsed.value.read_property("persist.demo.enabled", 16U);
    assert(enabled.ok() && enabled.value == "true");
}

void test_empty_snapshot_has_valid_root() {
    GuestPropertySnapshot empty;
    auto built = GuestPropertyAreaImageBuilder::build(empty);
    assert(built.ok());
    auto parsed = GuestPropertyAreaImage::parse(std::move(built.value));
    assert(parsed.ok());
    assert(parsed.value.properties().empty());
}

void test_invalid_snapshot_is_rejected() {
    GuestPropertySnapshot invalid;
    invalid.properties.push_back({"ro..bad", "value"});
    auto built = GuestPropertyAreaImageBuilder::build(invalid);
    assert(!built.ok());
    assert(built.error.code == EngineErrorCode::InvalidArgument);

    invalid.properties = {{"ro.value", std::string("bad\0value", 9U)}};
    built = GuestPropertyAreaImageBuilder::build(invalid);
    assert(!built.ok());
}

void test_mapping_is_sealed_and_read_only() {
    auto mapping = GuestPropertyAreaMapping::create(sample_snapshot());
    if (!mapping.ok()) {
        // Kernels without memfd sealing support must fail closed.
        assert(mapping.error.code == EngineErrorCode::ServiceUnavailable);
        return;
    }
    assert(mapping.value.valid());
    assert(mapping.value.size() >= 128U);

    struct stat status {};
    assert(::fstat(mapping.value.descriptor(), &status) == 0);
    assert(static_cast<std::size_t>(status.st_size) == mapping.value.size());

    void* writable = ::mmap(
        nullptr, mapping.value.size(), PROT_READ | PROT_WRITE,
        MAP_SHARED, mapping.value.descriptor(), 0);
    assert(writable == MAP_FAILED);
    assert(errno == EPERM || errno == EACCES);

    void* readable = ::mmap(
        nullptr, mapping.value.size(), PROT_READ,
        MAP_SHARED, mapping.value.descriptor(), 0);
    assert(readable != MAP_FAILED);
    std::vector<std::uint8_t> image(mapping.value.size());
    std::memcpy(image.data(), readable, image.size());
    assert(::munmap(readable, mapping.value.size()) == 0);

    auto parsed = GuestPropertyAreaImage::parse(std::move(image));
    assert(parsed.ok());
    const auto locale = parsed.value.read_property("ro.locale", 16U);
    assert(locale.ok() && locale.value == "en-GB");

    auto duplicate = mapping.value.duplicate_descriptor();
    assert(duplicate.ok());
    assert(::fcntl(duplicate.value, F_GETFD) >= 0);
    assert(::close(duplicate.value) == 0);
}

}  // namespace

int main() {
    test_builder_round_trip();
    test_empty_snapshot_has_valid_root();
    test_invalid_snapshot_is_rejected();
    test_mapping_is_sealed_and_read_only();
    return 0;
}
