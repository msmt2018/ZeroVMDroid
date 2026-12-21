#pragma once

#include "zerodroid/userspace_engine/engine_types.h"

#include <array>
#include <cstdint>

namespace zerodroid::userspace {

constexpr std::size_t kGuestArm64GeneralRegisterCount = 31U;

struct GuestArm64RegisterState final {
    std::array<std::uint64_t, kGuestArm64GeneralRegisterCount> x{};
    std::uint64_t stack_pointer{0U};
    std::uint64_t program_counter{0U};
    std::uint64_t processor_state{0U};
};

struct GuestArm64InitialStack final {
    std::uint64_t stack_pointer{0U};
    std::uint64_t argc{0U};
    std::uint64_t argv_address{0U};
    std::uint64_t envp_address{0U};
    std::uint64_t auxiliary_vector_address{0U};
};

class GuestArm64Abi final {
public:
    [[nodiscard]] static bool host_supports_native_execution() noexcept;
    [[nodiscard]] static EngineError validate_entry(
        std::uint64_t entry_point,
        std::uint64_t stack_pointer) noexcept;
};

}  // namespace zerodroid::userspace
