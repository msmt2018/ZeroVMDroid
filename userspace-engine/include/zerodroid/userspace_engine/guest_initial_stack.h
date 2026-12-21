#pragma once

#include "zerodroid/userspace_engine/engine_types.h"
#include "zerodroid/userspace_engine/guest_memory.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace zerodroid::userspace {

struct GuestAuxiliaryEntry final {
    std::uint64_t type{0U};
    std::uint64_t value{0U};
};

struct GuestInitialStackOptions final {
    std::size_t stack_size{1024U * 1024U};
    std::size_t maximum_argument_count{4096U};
    std::size_t maximum_environment_count{4096U};
    std::size_t maximum_string_bytes{1024U * 1024U};
};

struct GuestInitialStack final {
    GuestMemoryRegion memory;
    std::uintptr_t stack_pointer{0U};
    std::uintptr_t argument_vector{0U};
    std::uintptr_t environment_vector{0U};
    std::uintptr_t auxiliary_vector{0U};
    std::uintptr_t random_bytes{0U};
    std::size_t argument_count{0U};
    std::size_t environment_count{0U};
};

class GuestInitialStackBuilder final {
public:
    explicit GuestInitialStackBuilder(GuestInitialStackOptions options = {});

    [[nodiscard]] EngineResult<GuestInitialStack> build(
        const GuestAddressSpace& address_space,
        const std::vector<std::string>& arguments,
        const std::vector<std::string>& environment,
        const std::vector<GuestAuxiliaryEntry>& auxiliary_entries) const;

private:
    GuestInitialStackOptions options_;
};

}  // namespace zerodroid::userspace
