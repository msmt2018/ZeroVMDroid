#include "zerodroid/userspace_engine/guest_property_authorization_policy.h"

#include <algorithm>
#include <utility>

namespace zerodroid::userspace {

GuestPropertyContextAuthorizationPolicy::GuestPropertyContextAuthorizationPolicy(
    GuestPropertyContexts contexts,
    std::vector<GuestPropertyContextAccessRule> access_rules)
    : contexts_(std::move(contexts)),
      access_rules_(std::move(access_rules)) {}

EngineResult<bool> GuestPropertyContextAuthorizationPolicy::authorize_set(
    const GuestPropertyPeerIdentity& peer,
    const std::string& name,
    const std::string& value) const {
    if (peer.instance_id == 0U || peer.pid <= 0 || name.empty()) {
        return EngineResult<bool>::success(false);
    }

    const auto resolved = contexts_.resolve(name);
    if (!resolved.ok()) {
        // An unmapped property is denied rather than inheriting a permissive
        // synthetic default context.
        return EngineResult<bool>::success(false);
    }

    const auto valid_value = contexts_.validate_value(name, value);
    if (!valid_value.ok()) {
        return EngineResult<bool>::failure(
            valid_value.error.code, valid_value.error.message);
    }
    if (!valid_value.value) {
        return EngineResult<bool>::success(false);
    }

    for (const GuestPropertyContextAccessRule& rule : access_rules_) {
        if (rule.property_context != resolved.value.security_context) {
            continue;
        }

        const bool uid_allowed = std::find(
            rule.allowed_uids.begin(), rule.allowed_uids.end(), peer.uid) !=
            rule.allowed_uids.end();
        const bool gid_allowed = std::find(
            rule.allowed_gids.begin(), rule.allowed_gids.end(), peer.gid) !=
            rule.allowed_gids.end();
        const bool security_context_allowed =
            !peer.security_context.empty() &&
            std::find(
                rule.allowed_security_contexts.begin(),
                rule.allowed_security_contexts.end(),
                peer.security_context) != rule.allowed_security_contexts.end();

        if (uid_allowed || gid_allowed || security_context_allowed) {
            return EngineResult<bool>::success(true);
        }
    }

    return EngineResult<bool>::success(false);
}

}  // namespace zerodroid::userspace
