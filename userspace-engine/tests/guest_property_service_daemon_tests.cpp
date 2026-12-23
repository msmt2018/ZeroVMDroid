#include "zerodroid/userspace_engine/guest_property_service_daemon.h"

#include "zerodroid/userspace_engine/guest_property_area.h"

#include <cstdlib>
#include <cstdio>
#include <cstdio>
#include <string>
#include <vector>

namespace {

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "CHECK failed at %s:%d: %s\\n", __FILE__, __LINE__, #condition); std::abort(); } } while (false)

using namespace zerodroid::userspace;

class AllowProperties final : public GuestPropertyAuthorizationPolicy {
public:
    EngineResult<bool> authorize_set(
        const GuestPropertyPeerIdentity& peer,
        const std::string& name,
        const std::string&) const override {
        return EngineResult<bool>::success(
            peer.uid == 1000U && name.compare(0U, 5U, "test.") == 0);
    }
};

class FailingAuthorization final : public GuestPropertyAuthorizationPolicy {
public:
    EngineResult<bool> authorize_set(
        const GuestPropertyPeerIdentity&,
        const std::string&,
        const std::string&) const override {
        return EngineResult<bool>::failure(
            EngineErrorCode::PermissionDenied, "policy unavailable");
    }
};

GuestPropertyPeerIdentity peer() {
    GuestPropertyPeerIdentity identity{};
    identity.instance_id = 77U;
    identity.uid = 1000U;
    identity.gid = 1000U;
    identity.pid = 1234;
    identity.security_context = "u:r:untrusted_app:s0";
    return identity;
}

std::vector<std::uint8_t> request(
    const GuestPropertyProtocolVersion version,
    const std::string& name,
    const std::string& value) {
    const auto encoded = GuestPropertyServiceProtocol::encode_set_request(
        version, GuestPropertySetRequest{name, value});
    CHECK(encoded.ok());
    return encoded.value;
}

void test_default_deny_policy() {
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    DenyAllGuestPropertyAuthorizationPolicy deny;
    GuestPropertyServiceDaemon daemon(77U, deny, writer);
    const auto result = daemon.handle_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2,
        request(GuestPropertyProtocolVersion::LengthPrefixedV2, "test.key", "value"),
        peer());
    CHECK(!result.accepted);
    CHECK(result.service_error == kGuestPropertyServiceErrorPermissionDenied);
    CHECK(result.response.size() == 4U);
    CHECK(area.property_count() == 0U);
}

void test_authorized_write_and_scope() {
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    AllowProperties allow;
    GuestPropertyServiceDaemon daemon(77U, allow, writer);
    const auto result = daemon.handle_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2,
        request(GuestPropertyProtocolVersion::LengthPrefixedV2, "test.key", "value"),
        peer());
    CHECK(result.accepted);
    CHECK(result.service_error == kGuestPropertyServiceSuccess);
    const auto stored = area.read_property("test.key", 92U);
    CHECK(stored.ok());
    CHECK(stored.value == "value");

    auto wrong_vm = peer();
    wrong_vm.instance_id = 78U;
    const auto rejected = daemon.handle_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2,
        request(GuestPropertyProtocolVersion::LengthPrefixedV2, "test.other", "x"),
        wrong_vm);
    CHECK(!rejected.accepted);
    CHECK(rejected.service_error == kGuestPropertyServiceErrorPermissionDenied);
}

void test_policy_error_fails_closed() {
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    FailingAuthorization policy;
    GuestPropertyServiceDaemon daemon(77U, policy, writer);
    const auto result = daemon.handle_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2,
        request(GuestPropertyProtocolVersion::LengthPrefixedV2, "test.key", "value"),
        peer());
    CHECK(!result.accepted);
    CHECK(result.service_error == kGuestPropertyServiceErrorPermissionDenied);
    CHECK(area.property_count() == 0U);
}

void test_legacy_close_ack_has_no_payload() {
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    DenyAllGuestPropertyAuthorizationPolicy deny;
    GuestPropertyServiceDaemon daemon(77U, deny, writer);
    const auto result = daemon.handle_request(
        GuestPropertyProtocolVersion::LegacyV1,
        request(GuestPropertyProtocolVersion::LegacyV1, "test.key", "value"),
        peer());
    CHECK(!result.accepted);
    CHECK(result.service_error == kGuestPropertyServiceErrorPermissionDenied);
    CHECK(result.response.empty());
    CHECK(result.close_connection);
}

}  // namespace

int main() {
    test_default_deny_policy();
    test_authorized_write_and_scope();
    test_policy_error_fails_closed();
    test_legacy_close_ack_has_no_payload();
    return 0;
}
