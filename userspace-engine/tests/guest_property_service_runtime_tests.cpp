#include "zerodroid/userspace_engine/guest_property_service_runtime.h"

#include "zerodroid/userspace_engine/guest_property_area.h"
#include "zerodroid/userspace_engine/runtime_instance.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #condition); std::abort(); } } while (false)

using namespace zerodroid::userspace;

class FakeGuestFiles final : public GuestFileReader {
public:
    bool platform_present{true};
    bool fail_reads{false};

    EngineResult<std::vector<std::uint8_t>> read_file(
        const std::string& path, std::size_t maximum_bytes) const override {
        if (fail_reads) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::IoError, "injected Guest VFS failure");
        }
        if (path == "/system/etc/selinux/plat_property_contexts" &&
            platform_present) {
            const std::string contents =
                "test. u:object_r:test_prop:s0 prefix string\n";
            if (contents.size() > maximum_bytes) {
                return EngineResult<std::vector<std::uint8_t>>::failure(
                    EngineErrorCode::ResourceExhausted, "fixture too large");
            }
            return EngineResult<std::vector<std::uint8_t>>::success(
                std::vector<std::uint8_t>(contents.begin(), contents.end()));
        }
        return EngineResult<std::vector<std::uint8_t>>::failure(
            EngineErrorCode::FileNotFound, "not present");
    }
};

class NoopWriter final : public GuestPropertyWriter {
public:
    EngineResult<std::uint64_t> set_property(
        VmInstanceId, const std::string&, const std::string&) override {
        return EngineResult<std::uint64_t>::success(1U);
    }
};

void test_missing_platform_contexts_fail_before_socket_creation() {
    FakeGuestFiles files;
    files.platform_present = false;
    NoopWriter writer;
    PosixGuestPropertyPeerCredentialProvider credentials;
    GuestPropertyServiceRuntimeConfig config;
    config.instance_id = 77U;
    config.socket_path = "/tmp/zerodroid-property-runtime-missing.sock";

    const auto runtime = GuestPropertyServiceRuntime::create(
        files, writer, credentials, std::move(config));
    CHECK(!runtime.ok());
    CHECK(runtime.error.code == EngineErrorCode::FileNotFound);
    CHECK(runtime.value == nullptr);
}

void test_vfs_failure_is_not_treated_as_optional_absence() {
    FakeGuestFiles files;
    files.fail_reads = true;
    NoopWriter writer;
    PosixGuestPropertyPeerCredentialProvider credentials;
    GuestPropertyServiceRuntimeConfig config;
    config.instance_id = 77U;
    config.socket_path = "/tmp/zerodroid-property-runtime-io.sock";

    const auto runtime = GuestPropertyServiceRuntime::create(
        files, writer, credentials, std::move(config));
    CHECK(!runtime.ok());
    CHECK(runtime.error.code == EngineErrorCode::IoError);
}

void test_runtime_starts_and_stops_vm_scoped_listener() {
    FakeGuestFiles files;
    NoopWriter writer;
    PosixGuestPropertyPeerCredentialProvider credentials;
    GuestPropertyServiceRuntimeConfig config;
    config.instance_id = static_cast<VmInstanceId>(::getpid());
    config.socket_path = "/tmp/zerodroid-property-runtime-" +
        std::to_string(::getpid()) + ".sock";
    config.access_rules.push_back(GuestPropertyContextAccessRule{
        "u:object_r:test_prop:s0", {static_cast<std::uint32_t>(::getuid())}, {}, {}});

    auto created = GuestPropertyServiceRuntime::create(
        files, writer, credentials, std::move(config));
    CHECK(created.ok());
    CHECK(created.value != nullptr);
    CHECK(created.value->instance_id() == static_cast<VmInstanceId>(::getpid()));
    CHECK(!created.value->is_running());
    CHECK(created.value->start().ok());
    CHECK(created.value->is_running());
    CHECK(!created.value->start().ok());
    created.value->stop();
    CHECK(!created.value->is_running());
    created.value->stop();
}

void test_invalid_vm_identity_fails_closed() {
    FakeGuestFiles files;
    NoopWriter writer;
    PosixGuestPropertyPeerCredentialProvider credentials;
    GuestPropertyServiceRuntimeConfig config;
    config.instance_id = 0U;
    config.socket_path = "/tmp/zerodroid-property-runtime-invalid.sock";

    const auto runtime = GuestPropertyServiceRuntime::create(
        files, writer, credentials, std::move(config));
    CHECK(!runtime.ok());
    CHECK(runtime.error.code == EngineErrorCode::InvalidArgument);
}

}  // namespace

int main() {
    test_missing_platform_contexts_fail_before_socket_creation();
    test_vfs_failure_is_not_treated_as_optional_absence();
    test_runtime_starts_and_stops_vm_scoped_listener();
    test_invalid_vm_identity_fails_closed();
    return 0;
}
