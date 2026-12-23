#include "zerodroid/userspace_engine/guest_property_authorization_policy.h"

#include "zerodroid/userspace_engine/guest_property_area.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace {

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #condition); std::abort(); } } while (false)

using namespace zerodroid::userspace;

GuestPropertyContexts make_contexts() {
    const auto parsed = GuestPropertyContexts::parse(
        "test. u:object_r:test_prop:s0 prefix string\n"
        "ro.build.type u:object_r:build_prop:s0 exact string\n"
        "persist.feature.enabled u:object_r:feature_prop:s0 exact bool\n");
    CHECK(parsed.ok());
    return parsed.value;
}

GuestPropertyPeerIdentity make_peer() {
    GuestPropertyPeerIdentity peer{};
    peer.instance_id = 77U;
    peer.uid = 1000U;
    peer.gid = 1001U;
    peer.pid = 4321;
    return peer;
}

void test_uid_and_gid_rules_are_explicit() {
    std::vector<GuestPropertyContextAccessRule> rules;
    rules.push_back(GuestPropertyContextAccessRule{
        "u:object_r:test_prop:s0", {1000U}, {}, {}});
    rules.push_back(GuestPropertyContextAccessRule{
        "u:object_r:feature_prop:s0", {}, {1001U}, {}});
    GuestPropertyContextAuthorizationPolicy policy(make_contexts(), std::move(rules));
    const auto peer = make_peer();

    CHECK(policy.authorize_set(peer, "test.value", "payload").value);
    CHECK(policy.authorize_set(peer, "persist.feature.enabled", "true").value);
    CHECK(!policy.authorize_set(peer, "persist.feature.enabled", "yes").ok());
    CHECK(!policy.authorize_set(peer, "ro.build.type", "user").value);
    CHECK(!policy.authorize_set(peer, "unmapped.value", "x").value);
}

void test_security_context_rule_requires_nonempty_peer_context() {
    std::vector<GuestPropertyContextAccessRule> rules;
    rules.push_back(GuestPropertyContextAccessRule{
        "u:object_r:test_prop:s0", {}, {}, {"u:r:system_server:s0"}});
    GuestPropertyContextAuthorizationPolicy policy(make_contexts(), std::move(rules));
    auto peer = make_peer();

    CHECK(!policy.authorize_set(peer, "test.value", "payload").value);
    peer.security_context = "u:r:system_server:s0";
    CHECK(policy.authorize_set(peer, "test.value", "payload").value);
}

void test_context_policy_dispatches_property_service_writes() {
    GuestPropertyArea area;
    GuestPropertyAreaWriter writer(area);
    std::vector<GuestPropertyContextAccessRule> rules;
    rules.push_back(GuestPropertyContextAccessRule{
        "u:object_r:test_prop:s0", {1000U}, {}, {}});
    GuestPropertyContextAuthorizationPolicy policy(make_contexts(), std::move(rules));
    GuestPropertyServiceDaemon daemon(77U, policy, writer);

    const auto encoded = GuestPropertyServiceProtocol::encode_set_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2,
        GuestPropertySetRequest{"test.dispatch", "integrated"});
    CHECK(encoded.ok());
    const auto accepted = daemon.handle_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2, encoded.value, make_peer());
    CHECK(accepted.accepted);
    CHECK(accepted.service_error == kGuestPropertyServiceSuccess);
    const auto stored = area.read_property("test.dispatch", 92U);
    CHECK(stored.ok() && stored.value == "integrated");

    const auto invalid_value = GuestPropertyServiceProtocol::encode_set_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2,
        GuestPropertySetRequest{"persist.feature.enabled", "enabled"});
    CHECK(invalid_value.ok());
    const auto rejected = daemon.handle_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2, invalid_value.value, make_peer());
    CHECK(!rejected.accepted);
    CHECK(rejected.service_error == kGuestPropertyServiceErrorInvalidValue);
}

void test_empty_rules_and_invalid_identity_fail_closed() {
    GuestPropertyContextAuthorizationPolicy policy(make_contexts(), {});
    auto peer = make_peer();
    CHECK(!policy.authorize_set(peer, "test.value", "payload").value);
    peer.instance_id = 0U;
    CHECK(!policy.authorize_set(peer, "test.value", "payload").value);
    peer.instance_id = 77U;
    peer.pid = 0;
    CHECK(!policy.authorize_set(peer, "test.value", "payload").value);
}

}  // namespace

int main() {
    test_uid_and_gid_rules_are_explicit();
    test_security_context_rule_requires_nonempty_peer_context();
    test_context_policy_dispatches_property_service_writes();
    test_empty_rules_and_invalid_identity_fail_closed();
    return 0;
}
