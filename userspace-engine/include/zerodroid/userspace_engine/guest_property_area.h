#pragma once

#include "zerodroid/userspace_engine/guest_property_reader.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

namespace zerodroid::userspace {

// Bounded in-process property storage owned by exactly one Guest VM.
// This is the engine's property-area model, not an Android prop_area mmap
// wire-format parser and not a replacement for the Binder property service.
struct GuestPropertyAreaOptions final {
    std::size_t maximum_properties{4096U};
    std::size_t maximum_total_bytes{256U * 1024U};
    std::size_t maximum_name_bytes{96U};
    std::size_t maximum_value_bytes{91U};
};

struct GuestPropertyUpdate final {
    std::string name;
    std::string value;
};

struct GuestPropertyRecord final {
    std::string name;
    std::string value;
};

struct GuestPropertySnapshot final {
    std::uint64_t serial{0U};
    std::vector<GuestPropertyRecord> properties;
};

class GuestPropertyArea final : public GuestPropertyReader {
public:
    explicit GuestPropertyArea(GuestPropertyAreaOptions options = {});

    [[nodiscard]] EngineResult<std::string> read_property(
        const std::string& name,
        std::size_t maximum_value_bytes) const override;

    [[nodiscard]] EngineResult<std::uint64_t> set_property(
        std::string name,
        std::string value);

    // Applies the complete batch atomically. Duplicate names and any invalid
    // or over-capacity entry reject the whole batch without changing state.
    [[nodiscard]] EngineResult<std::uint64_t> set_properties(
        const std::vector<GuestPropertyUpdate>& updates);

    [[nodiscard]] GuestPropertySnapshot snapshot() const;
    [[nodiscard]] std::uint64_t serial() const noexcept;
    [[nodiscard]] std::size_t property_count() const noexcept;
    [[nodiscard]] std::size_t used_bytes() const noexcept;

private:
    [[nodiscard]] bool valid_name(const std::string& name) const noexcept;
    [[nodiscard]] bool valid_value(const std::string& value) const noexcept;

    GuestPropertyAreaOptions options_;
    mutable std::shared_mutex mutex_;
    std::map<std::string, std::string> properties_;
    std::uint64_t serial_{0U};
    std::size_t used_bytes_{0U};
};

}  // namespace zerodroid::userspace
