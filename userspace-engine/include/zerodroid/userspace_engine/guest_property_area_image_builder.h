#pragma once

#include "zerodroid/userspace_engine/guest_property_area.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace zerodroid::userspace {

struct GuestPropertyAreaImageBuilderOptions final {
    std::size_t maximum_image_bytes{1024U * 1024U};
    std::size_t area_size_bytes{128U * 1024U};
    std::size_t maximum_properties{8192U};
    std::size_t maximum_name_bytes{256U};
    std::size_t maximum_value_bytes{91U};
};

class GuestPropertyAreaImageBuilder final {
public:
    [[nodiscard]] static EngineResult<std::vector<std::uint8_t>> build(
        const GuestPropertySnapshot& snapshot,
        GuestPropertyAreaImageBuilderOptions options = {});
};

}  // namespace zerodroid::userspace
