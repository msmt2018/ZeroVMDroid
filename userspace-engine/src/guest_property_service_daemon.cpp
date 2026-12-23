#include "zerodroid/userspace_engine/guest_property_service_daemon.h"

#include "zerodroid/userspace_engine/guest_property_area.h"

namespace zerodroid::userspace {

EngineResult<bool> DenyAllGuestPropertyAuthorizationPolicy::authorize_set(
    const GuestPropertyPeerIdentity&,
    const std::string&,
    const std::string&) const {
    return EngineResult<bool>::success(false);
}

GuestPropertyAreaWriter::GuestPropertyAreaWriter(GuestPropertyArea& area)
    : area_(area) {}

EngineResult<std::uint64_t> GuestPropertyAreaWriter::set_property(
    const VmInstanceId,
    const std::string& name,
    const std::string& value) {
    return area_.set_property(name, value);
}

GuestPropertyServiceDaemon::GuestPropertyServiceDaemon(
    const VmInstanceId instance_id,
    GuestPropertyAuthorizationPolicy& authorization,
    GuestPropertyWriter& writer,
    const GuestPropertyProtocolLimits limits)
    : instance_id_(instance_id),
      authorization_(authorization),
      writer_(writer),
      limits_(limits) {}

std::uint32_t GuestPropertyServiceDaemon::map_error(
    const EngineError& error) noexcept {
    switch (error.code) {
        case EngineErrorCode::PermissionDenied:
            return kGuestPropertyServiceErrorPermissionDenied;
        case EngineErrorCode::InvalidArgument:
            return kGuestPropertyServiceErrorInvalidValue;
        case EngineErrorCode::ResourceExhausted:
            return kGuestPropertyServiceErrorInvalidValue;
        case EngineErrorCode::ServiceUnavailable:
        case EngineErrorCode::TransportFailed:
        case EngineErrorCode::IoError:
        case EngineErrorCode::DescriptorNotFound:
        case EngineErrorCode::FileNotFound:
        case EngineErrorCode::DescriptorOperationFailed:
            return kGuestPropertyServiceErrorSetFailed;
        case EngineErrorCode::None:
            return kGuestPropertyServiceSuccess;
        case EngineErrorCode::InvalidState:
        case EngineErrorCode::SyscallNotRegistered:
        case EngineErrorCode::SyscallHandlerFailed:
        case EngineErrorCode::InternalError:
            return kGuestPropertyServiceErrorSetFailed;
    }
    return kGuestPropertyServiceErrorSetFailed;
}

GuestPropertyServiceDispatchResult GuestPropertyServiceDaemon::handle_request(
    const GuestPropertyProtocolVersion version,
    const std::vector<std::uint8_t>& frame,
    const GuestPropertyPeerIdentity& peer) {
    GuestPropertyServiceDispatchResult result{};

    if (peer.instance_id != instance_id_) {
        result.service_error = kGuestPropertyServiceErrorPermissionDenied;
    } else {
        const auto decoded =
            GuestPropertyServiceProtocol::decode_set_request(version, frame, limits_);
        if (!decoded.ok()) {
            result.service_error = map_error(decoded.error);
        } else {
            const auto authorized = authorization_.authorize_set(
                peer, decoded.value.name, decoded.value.value);
            if (!authorized.ok()) {
                result.service_error = map_error(authorized.error);
            } else if (!authorized.value) {
                result.service_error = kGuestPropertyServiceErrorPermissionDenied;
            } else {
                const auto written = writer_.set_property(
                    instance_id_, decoded.value.name, decoded.value.value);
                if (!written.ok()) {
                    result.service_error = map_error(written.error);
                } else {
                    result.accepted = true;
                    result.service_error = kGuestPropertyServiceSuccess;
                }
            }
        }
    }

    if (version == GuestPropertyProtocolVersion::LengthPrefixedV2) {
        const auto response =
            GuestPropertyServiceProtocol::encode_set_response(result.service_error);
        if (response.ok()) {
            result.response = response.value;
        } else {
            result.accepted = false;
            result.service_error = kGuestPropertyServiceErrorSetFailed;
        }
    }
    // Legacy v1 acknowledges only by closing the connection; it has no
    // response payload and cannot communicate a structured service error.
    return result;
}

}  // namespace zerodroid::userspace
