#pragma once

#include "zerodroid/userspace_engine/engine_types.h"
#include "zerodroid/userspace_engine/guest_property_service_protocol.h"

#include <cstdint>
#include <string>
#include <vector>

namespace zerodroid::userspace {

class GuestPropertyArea;

struct GuestPropertyPeerIdentity final {
    VmInstanceId instance_id{0U};
    std::uint32_t uid{0U};
    std::uint32_t gid{0U};
    std::int32_t pid{0};
    std::string security_context;
};

class GuestPropertyAuthorizationPolicy {
public:
    virtual ~GuestPropertyAuthorizationPolicy() = default;

    // Implementations must validate both the Guest identity and property
    // policy. Errors and false both deny the request.
    [[nodiscard]] virtual EngineResult<bool> authorize_set(
        const GuestPropertyPeerIdentity& peer,
        const std::string& name,
        const std::string& value) const = 0;
};

// Safe default until a Guest property_contexts/SELinux policy adapter is
// supplied. It deliberately grants no property writes.
class DenyAllGuestPropertyAuthorizationPolicy final
    : public GuestPropertyAuthorizationPolicy {
public:
    [[nodiscard]] EngineResult<bool> authorize_set(
        const GuestPropertyPeerIdentity& peer,
        const std::string& name,
        const std::string& value) const override;
};

class GuestPropertyWriter {
public:
    virtual ~GuestPropertyWriter() = default;

    [[nodiscard]] virtual EngineResult<std::uint64_t> set_property(
        VmInstanceId instance_id,
        const std::string& name,
        const std::string& value) = 0;
};

class GuestPropertyAreaWriter final : public GuestPropertyWriter {
public:
    explicit GuestPropertyAreaWriter(GuestPropertyArea& area);
    [[nodiscard]] EngineResult<std::uint64_t> set_property(
        VmInstanceId instance_id,
        const std::string& name,
        const std::string& value) override;

private:
    GuestPropertyArea& area_;
};

struct GuestPropertyServiceDispatchResult final {
    bool accepted{false};
    bool close_connection{true};
    std::uint32_t service_error{kGuestPropertyServiceErrorSetFailed};
    std::vector<std::uint8_t> response;
};

// Protocol dispatcher only. The caller owns the listening socket, obtains
// peer credentials from the accepted Guest socket, and supplies the complete
// bounded frame. It does not pretend to provide SELinux or init integration.
class GuestPropertyServiceDaemon final {
public:
    GuestPropertyServiceDaemon(
        VmInstanceId instance_id,
        GuestPropertyAuthorizationPolicy& authorization,
        GuestPropertyWriter& writer,
        GuestPropertyProtocolLimits limits = {});

    [[nodiscard]] GuestPropertyServiceDispatchResult handle_request(
        GuestPropertyProtocolVersion version,
        const std::vector<std::uint8_t>& frame,
        const GuestPropertyPeerIdentity& peer);

private:
    [[nodiscard]] static std::uint32_t map_error(const EngineError& error) noexcept;

    const VmInstanceId instance_id_;
    GuestPropertyAuthorizationPolicy& authorization_;
    GuestPropertyWriter& writer_;
    const GuestPropertyProtocolLimits limits_;
};

}  // namespace zerodroid::userspace
