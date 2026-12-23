#pragma once

#include "zerodroid/userspace_engine/guest_property_contexts.h"
#include "zerodroid/userspace_engine/guest_property_service_daemon.h"

#include <cstdint>
#include <string>
#include <vector>

namespace zerodroid::userspace {

// A rule grants writes to one resolved property context when at least one
// explicitly configured peer principal matches. Empty principal lists deny.
struct GuestPropertyContextAccessRule final {
    std::string property_context;
    std::vector<std::uint32_t> allowed_uids;
    std::vector<std::uint32_t> allowed_gids;
    std::vector<std::string> allowed_security_contexts;
};

// This policy combines AOSP property_contexts name/type resolution with an
// explicit kernel peer credential allow-list. It is not SELinux enforcement: SO_PEERCRED
// currently supplies UID/GID/PID, while security_context may remain empty.
class GuestPropertyContextAuthorizationPolicy final
    : public GuestPropertyAuthorizationPolicy {
public:
    GuestPropertyContextAuthorizationPolicy(
        GuestPropertyContexts contexts,
        std::vector<GuestPropertyContextAccessRule> access_rules);

    [[nodiscard]] EngineResult<bool> authorize_set(
        const GuestPropertyPeerIdentity& peer,
        const std::string& name,
        const std::string& value) const override;

private:
    const GuestPropertyContexts contexts_;
    const std::vector<GuestPropertyContextAccessRule> access_rules_;
};

}  // namespace zerodroid::userspace
