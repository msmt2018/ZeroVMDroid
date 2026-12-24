#pragma once

#include "zerodroid/userspace_engine/engine_types.h"
#include "zerodroid/userspace_engine/guest_property_area_image_builder.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace zerodroid::userspace {

// Owns a sealed, immutable Linux memfd containing a Bionic property-area image.
// The descriptor is suitable for read-only Guest mmap; writes are rejected by
// kernel seals. It represents one snapshot and does not live-update.
class GuestPropertyAreaMapping final {
public:
    GuestPropertyAreaMapping() noexcept = default;
    GuestPropertyAreaMapping(const GuestPropertyAreaMapping&) = delete;
    GuestPropertyAreaMapping& operator=(const GuestPropertyAreaMapping&) = delete;
    GuestPropertyAreaMapping(GuestPropertyAreaMapping&& other) noexcept;
    GuestPropertyAreaMapping& operator=(GuestPropertyAreaMapping&& other) noexcept;
    ~GuestPropertyAreaMapping();

    [[nodiscard]] static EngineResult<GuestPropertyAreaMapping> create(
        const GuestPropertySnapshot& snapshot,
        GuestPropertyAreaImageBuilderOptions options = {});

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] HostFd descriptor() const noexcept;
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] EngineResult<HostFd> duplicate_descriptor() const;
    void reset() noexcept;

private:
    GuestPropertyAreaMapping(HostFd fd, std::size_t size) noexcept;

    HostFd fd_{kInvalidHostFd};
    std::size_t size_{0U};
};

}  // namespace zerodroid::userspace
