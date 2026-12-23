#pragma once

#include "zerodroid/userspace_engine/guest_property_reader.h"
#include "zerodroid/userspace_engine/guest_property_area.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace zerodroid::userspace {

struct GuestPropertyAreaImageOptions final {
    std::size_t maximum_image_bytes{1024U * 1024U};
    std::size_t maximum_properties{8192U};
    std::size_t maximum_trie_nodes{32768U};
    std::size_t maximum_name_bytes{256U};
    std::size_t maximum_value_bytes{91U};
};

class GuestPropertyAreaImage final : public GuestPropertyReader {
public:
    GuestPropertyAreaImage() = default;

    [[nodiscard]] static EngineResult<GuestPropertyAreaImage> parse(
        std::vector<std::uint8_t> image,
        GuestPropertyAreaImageOptions options = {});

    [[nodiscard]] EngineResult<std::string> read_property(
        const std::string& name,
        std::size_t maximum_value_bytes) const override;

    [[nodiscard]] const std::vector<GuestPropertyRecord>& properties() const noexcept;
    [[nodiscard]] std::uint32_t area_serial() const noexcept;
    [[nodiscard]] std::uint32_t bytes_used() const noexcept;

private:
    std::vector<GuestPropertyRecord> properties_;
    std::uint32_t area_serial_{0U};
    std::uint32_t bytes_used_{0U};
};

}  // namespace zerodroid::userspace
