#pragma once

#include "zerodroid/userspace_engine/engine_types.h"
#include "zerodroid/userspace_engine/guest_memory.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace zerodroid::userspace {

struct GuestElfLoadOptions final {
    bool require_aarch64{true};
    bool reject_writable_executable_pages{true};
    std::size_t maximum_program_headers{256U};
    std::size_t maximum_image_size{1024U * 1024U * 1024U};
};

struct GuestElfLoadSegment final {
    std::uint32_t type{0U};
    std::uint64_t virtual_address{0U};
    std::uint64_t memory_size{0U};
    GuestMemoryProtection protection{GuestMemoryProtection::None};
};

struct LoadedGuestElf final {
    GuestMemoryRegion memory;
    std::uintptr_t load_bias{0U};
    std::uintptr_t entry_point{0U};
    std::uintptr_t program_header_address{0U};
    std::uint16_t program_header_entry_size{0U};
    std::uint16_t program_header_count{0U};
    std::uintptr_t image_begin{0U};
    std::uintptr_t image_end{0U};
    std::string interpreter;
    std::vector<GuestElfLoadSegment> load_segments;
    bool relro_applied{false};
};

class GuestElfLoader final {
public:
    explicit GuestElfLoader(GuestElfLoadOptions options = {});

    [[nodiscard]] EngineResult<LoadedGuestElf> load(
        const std::vector<std::uint8_t>& image,
        const GuestAddressSpace& address_space) const;

private:
    GuestElfLoadOptions options_;
};

}  // namespace zerodroid::userspace
