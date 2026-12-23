#include "zerodroid/userspace_engine/guest_property_service_client.h"

#include <cassert>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace zerodroid::userspace;

namespace {

class MapPropertyReader final : public GuestPropertyReader {
public:
    EngineResult<std::string> read_property(
        const std::string& name, std::size_t maximum_value_bytes) const override {
        if (name != "ro.property_service.version") {
            return EngineResult<std::string>::failure(
                EngineErrorCode::FileNotFound, "missing property");
        }
        const std::string value = "2";
        if (value.size() > maximum_value_bytes) {
            return EngineResult<std::string>::failure(
                EngineErrorCode::ResourceExhausted, "value too long");
        }
        return EngineResult<std::string>::success(value);
    }
};

class FakePropertyTransport final : public GuestPropertySocketTransport {
public:
    EngineResult<std::vector<std::uint8_t>> transact(
        VmInstanceId instance_id,
        const std::vector<std::uint8_t>& request,
        bool response_expected) override {
        last_instance = instance_id;
        last_request = request;
        last_response_expected = response_expected;
        if (fail_transport) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::TransportFailed, "injected transport failure");
        }
        if (!response_expected) {
            return EngineResult<std::vector<std::uint8_t>>::success({});
        }
        return GuestPropertyServiceProtocol::encode_set_response(service_error);
    }

    void close(VmInstanceId instance_id) noexcept override {
        closed_instance = instance_id;
        ++close_count;
    }

    VmInstanceId last_instance{0U};
    VmInstanceId closed_instance{0U};
    std::vector<std::uint8_t> last_request;
    bool last_response_expected{false};
    bool fail_transport{false};
    std::uint32_t service_error{0U};
    std::size_t close_count{0U};
};

void test_v2_round_trip() {
    const GuestPropertySetRequest request{"persist.demo.flag", "enabled"};
    const auto encoded = GuestPropertyServiceProtocol::encode_set_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2, request);
    assert(encoded.ok());
    const auto decoded = GuestPropertyServiceProtocol::decode_set_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2, encoded.value);
    assert(decoded.ok());
    assert(decoded.value.name == request.name);
    assert(decoded.value.value == request.value);

    const auto response_bytes =
        GuestPropertyServiceProtocol::encode_set_response(0U);
    assert(response_bytes.ok());
    const auto response = GuestPropertyServiceProtocol::decode_set_response(
        GuestPropertyProtocolVersion::LengthPrefixedV2, response_bytes.value);
    assert(response.ok() && response.value.service_error == 0U);
}

void test_legacy_fixed_frame() {
    const GuestPropertySetRequest request{"persist.demo", "1"};
    const auto encoded = GuestPropertyServiceProtocol::encode_set_request(
        GuestPropertyProtocolVersion::LegacyV1, request);
    assert(encoded.ok());
    assert(encoded.value.size() == 4U + 32U + 92U);
    const auto decoded = GuestPropertyServiceProtocol::decode_set_request(
        GuestPropertyProtocolVersion::LegacyV1, encoded.value);
    assert(decoded.ok());
    assert(decoded.value.name == request.name);
    assert(decoded.value.value == request.value);

    const auto response = GuestPropertyServiceProtocol::decode_set_response(
        GuestPropertyProtocolVersion::LegacyV1, {});
    assert(response.ok());
    assert(!GuestPropertyServiceProtocol::decode_set_response(
        GuestPropertyProtocolVersion::LegacyV1, {0U}).ok());
}

void test_malformed_frames() {
    assert(!GuestPropertyServiceProtocol::decode_set_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2, {1U, 2U}).ok());

    auto encoded = GuestPropertyServiceProtocol::encode_set_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2,
        GuestPropertySetRequest{"persist.demo", "x"});
    assert(encoded.ok());
    encoded.value[4U] = 0xffU;
    encoded.value[5U] = 0xffU;
    encoded.value[6U] = 0xffU;
    encoded.value[7U] = 0x7fU;
    assert(!GuestPropertyServiceProtocol::decode_set_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2, encoded.value).ok());

    assert(!GuestPropertyServiceProtocol::decode_set_response(
        GuestPropertyProtocolVersion::LengthPrefixedV2, {0U, 0U}).ok());
    assert(!GuestPropertyServiceProtocol::encode_set_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2,
        GuestPropertySetRequest{"persist..invalid", "x"}).ok());
    assert(!GuestPropertyServiceProtocol::encode_set_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2,
        GuestPropertySetRequest{"persist.demo", std::string("a\0b", 3U)}).ok());
}

void test_bounds_and_version_selection() {
    GuestPropertyProtocolLimits limits;
    limits.maximum_message_bytes = 16U;
    auto encoded = GuestPropertyServiceProtocol::encode_set_request(
        GuestPropertyProtocolVersion::LengthPrefixedV2,
        GuestPropertySetRequest{"persist.longname", "value"}, limits);
    assert(!encoded.ok());
    assert(encoded.error.code == EngineErrorCode::ResourceExhausted);

    encoded = GuestPropertyServiceProtocol::encode_set_request(
        GuestPropertyProtocolVersion::LegacyV1,
        GuestPropertySetRequest{"a_property_name_that_is_too_long", "v"});
    assert(!encoded.ok());

    const auto legacy = GuestPropertyServiceProtocol::select_version(1U);
    const auto modern = GuestPropertyServiceProtocol::select_version(2U);
    assert(legacy.ok() &&
           legacy.value == GuestPropertyProtocolVersion::LegacyV1);
    assert(modern.ok() &&
           modern.value == GuestPropertyProtocolVersion::LengthPrefixedV2);
}

void test_client_transport_and_lifecycle() {
    MapPropertyReader reader;
    FakePropertyTransport transport;
    GuestPropertyServiceClient client(
        42U, GuestPropertyProtocolVersion::LengthPrefixedV2, transport, reader);

    const auto read = client.read_property("ro.property_service.version", 8U);
    assert(read.ok() && read.value == "2");

    const auto set = client.set_property("persist.demo.flag", "1");
    assert(set.ok());
    assert(transport.last_instance == 42U);
    assert(transport.last_response_expected);

    transport.service_error = kGuestPropertyServiceErrorPermissionDenied;
    const auto denied = client.set_property("persist.demo.flag", "0");
    assert(!denied.ok());
    assert(denied.error.code == EngineErrorCode::PermissionDenied);

    transport.fail_transport = true;
    const auto failed = client.set_property("persist.demo.flag", "0");
    assert(!failed.ok());
    assert(failed.error.code == EngineErrorCode::TransportFailed);

    client.close();
    assert(client.is_closed());
    assert(transport.closed_instance == 42U);
    assert(transport.close_count == 1U);
    assert(!client.set_property("persist.demo.flag", "0").ok());
    assert(!client.read_property("ro.property_service.version", 8U).ok());
    client.close();
    assert(transport.close_count == 1U);
}

void test_legacy_client_acknowledgement() {
    MapPropertyReader reader;
    FakePropertyTransport transport;
    GuestPropertyServiceClient client(
        7U, GuestPropertyProtocolVersion::LegacyV1, transport, reader);
    const auto result = client.set_property("persist.demo.flag", "1");
    assert(result.ok());
    assert(!transport.last_response_expected);
}

}  // namespace

int main() {
    test_v2_round_trip();
    test_legacy_fixed_frame();
    test_malformed_frames();
    test_bounds_and_version_selection();
    test_client_transport_and_lifecycle();
    test_legacy_client_acknowledgement();
    return 0;
}
