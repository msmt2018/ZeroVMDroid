#include "zerodroid/userspace_engine/guest_property_service_client.h"

#include <utility>

namespace zerodroid::userspace {

GuestPropertyServiceClient::GuestPropertyServiceClient(
    const VmInstanceId instance_id,
    const GuestPropertyProtocolVersion protocol_version,
    GuestPropertySocketTransport& transport,
    const GuestPropertyReader& property_snapshot_reader,
    const GuestPropertyProtocolLimits limits)
    : instance_id_(instance_id),
      protocol_version_(protocol_version),
      transport_(transport),
      property_snapshot_reader_(property_snapshot_reader),
      limits_(limits) {}

GuestPropertyServiceClient::~GuestPropertyServiceClient() {
    close();
}

EngineResult<std::string> GuestPropertyServiceClient::read_property(
    const std::string& name,
    const std::size_t maximum_value_bytes) const {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (closed_) {
            return EngineResult<std::string>::failure(
                EngineErrorCode::InvalidState,
                "Guest property service client is closed");
        }
    }
    return property_snapshot_reader_.read_property(name, maximum_value_bytes);
}

EngineResult<std::uint32_t> GuestPropertyServiceClient::set_property(
    const std::string& name,
    const std::string& value) {
    const auto encoded = GuestPropertyServiceProtocol::encode_set_request(
        protocol_version_, GuestPropertySetRequest{name, value}, limits_);
    if (!encoded.ok()) {
        return EngineResult<std::uint32_t>::failure(
            encoded.error.code, encoded.error.message);
    }

    const std::lock_guard<std::mutex> lock(mutex_);
    if (closed_) {
        return EngineResult<std::uint32_t>::failure(
            EngineErrorCode::InvalidState,
            "Guest property service client is closed");
    }

    const bool response_expected =
        protocol_version_ == GuestPropertyProtocolVersion::LengthPrefixedV2;
    const auto transaction = transport_.transact(
        instance_id_, encoded.value, response_expected);
    if (!transaction.ok()) {
        return EngineResult<std::uint32_t>::failure(
            transaction.error.code, transaction.error.message);
    }

    const auto response = GuestPropertyServiceProtocol::decode_set_response(
        protocol_version_, transaction.value);
    if (!response.ok()) {
        return EngineResult<std::uint32_t>::failure(
            response.error.code, response.error.message);
    }
    if (response.value.service_error != kGuestPropertyServiceSuccess) {
        const EngineError error = map_service_error(response.value.service_error);
        return EngineResult<std::uint32_t>::failure(error.code, error.message);
    }
    return EngineResult<std::uint32_t>::success(response.value.service_error);
}

void GuestPropertyServiceClient::close() noexcept {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (!closed_) {
        closed_ = true;
        transport_.close(instance_id_);
    }
}

bool GuestPropertyServiceClient::is_closed() const noexcept {
    const std::lock_guard<std::mutex> lock(mutex_);
    return closed_;
}

VmInstanceId GuestPropertyServiceClient::instance_id() const noexcept {
    return instance_id_;
}

EngineError GuestPropertyServiceClient::map_service_error(
    const std::uint32_t error) const {
    switch (error) {
        case kGuestPropertyServiceErrorPermissionDenied:
            return EngineError{
                EngineErrorCode::PermissionDenied,
                "Guest property service denied the property update"};
        case kGuestPropertyServiceErrorReadOnly:
            return EngineError{
                EngineErrorCode::PermissionDenied,
                "Guest property service rejected an immutable property"};
        case kGuestPropertyServiceErrorInvalidName:
            return EngineError{
                EngineErrorCode::InvalidArgument,
                "Guest property service rejected the property name"};
        case kGuestPropertyServiceErrorInvalidValue:
            return EngineError{
                EngineErrorCode::InvalidArgument,
                "Guest property service rejected the property value"};
        case kGuestPropertyServiceErrorReadCommand:
        case kGuestPropertyServiceErrorReadData:
        case kGuestPropertyServiceErrorInvalidCommand:
            return EngineError{
                EngineErrorCode::InvalidArgument,
                "Guest property service rejected the protocol frame"};
        case kGuestPropertyServiceErrorControlMessage:
        case kGuestPropertyServiceErrorSetFailed:
        default:
            return EngineError{
                EngineErrorCode::ServiceUnavailable,
                "Guest property service failed the property update"};
    }
}

}  // namespace zerodroid::userspace
