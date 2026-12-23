#pragma once

#include "zerodroid/userspace_engine/guest_property_reader.h"
#include "zerodroid/userspace_engine/guest_property_service_protocol.h"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace zerodroid::userspace {

// The transport owns the actual Guest namespace/socket implementation. For
// LegacyV1, transact() must report success only after the peer closes the
// accepted connection (the AOSP legacy acknowledgement); V2 returns exactly
// one little-endian uint32 service result. Implementations must be scoped to
// the supplied VM id and must never connect to the Host property socket.
class GuestPropertySocketTransport {
public:
    virtual ~GuestPropertySocketTransport() = default;

    [[nodiscard]] virtual EngineResult<std::vector<std::uint8_t>> transact(
        VmInstanceId instance_id,
        const std::vector<std::uint8_t>& request,
        bool response_expected) = 0;

    virtual void close(VmInstanceId instance_id) noexcept = 0;
};

// Reads are served from the latest Guest prop_area snapshot; writes use the
// AOSP property_service socket protocol. This reflects the actual Android
// split: Bionic reads the mapped property area and sends writes to init.
class GuestPropertyServiceClient final : public GuestPropertyReader {
public:
    GuestPropertyServiceClient(
        VmInstanceId instance_id,
        GuestPropertyProtocolVersion protocol_version,
        GuestPropertySocketTransport& transport,
        const GuestPropertyReader& property_snapshot_reader,
        GuestPropertyProtocolLimits limits = {});

    ~GuestPropertyServiceClient() override;

    GuestPropertyServiceClient(const GuestPropertyServiceClient&) = delete;
    GuestPropertyServiceClient& operator=(const GuestPropertyServiceClient&) = delete;
    GuestPropertyServiceClient(GuestPropertyServiceClient&&) = delete;
    GuestPropertyServiceClient& operator=(GuestPropertyServiceClient&&) = delete;

    [[nodiscard]] EngineResult<std::string> read_property(
        const std::string& name,
        std::size_t maximum_value_bytes) const override;

    [[nodiscard]] EngineResult<std::uint32_t> set_property(
        const std::string& name,
        const std::string& value);

    void close() noexcept;
    [[nodiscard]] bool is_closed() const noexcept;
    [[nodiscard]] VmInstanceId instance_id() const noexcept;

private:
    [[nodiscard]] EngineError map_service_error(std::uint32_t error) const;

    const VmInstanceId instance_id_;
    const GuestPropertyProtocolVersion protocol_version_;
    GuestPropertySocketTransport& transport_;
    const GuestPropertyReader& property_snapshot_reader_;
    const GuestPropertyProtocolLimits limits_;
    mutable std::mutex mutex_;
    bool closed_{false};
};

}  // namespace zerodroid::userspace
