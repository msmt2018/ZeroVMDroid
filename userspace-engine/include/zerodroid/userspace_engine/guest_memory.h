#pragma once

#include "zerodroid/userspace_engine/engine_types.h"

#include <cstddef>
#include <cstdint>

namespace zerodroid::userspace {

enum class GuestMemoryProtection : std::uint8_t {
    None = 0,
    Read = 1U << 0U,
    Write = 1U << 1U,
    Execute = 1U << 2U
};

[[nodiscard]] constexpr GuestMemoryProtection operator|(
    GuestMemoryProtection left,
    GuestMemoryProtection right) noexcept {
    return static_cast<GuestMemoryProtection>(
        static_cast<std::uint8_t>(left) | static_cast<std::uint8_t>(right));
}

[[nodiscard]] constexpr bool has_protection(
    GuestMemoryProtection value,
    GuestMemoryProtection flag) noexcept {
    return (static_cast<std::uint8_t>(value) & static_cast<std::uint8_t>(flag)) != 0U;
}

class GuestMemoryRegion final {
public:
    GuestMemoryRegion() noexcept = default;
    GuestMemoryRegion(void* address, std::size_t size) noexcept;
    GuestMemoryRegion(const GuestMemoryRegion&) = delete;
    GuestMemoryRegion& operator=(const GuestMemoryRegion&) = delete;
    GuestMemoryRegion(GuestMemoryRegion&& other) noexcept;
    GuestMemoryRegion& operator=(GuestMemoryRegion&& other) noexcept;
    ~GuestMemoryRegion();

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] void* data() noexcept;
    [[nodiscard]] const void* data() const noexcept;
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] std::uintptr_t guest_base() const noexcept;

    [[nodiscard]] EngineError protect(
        std::size_t offset,
        std::size_t length,
        GuestMemoryProtection protection) noexcept;
    [[nodiscard]] EngineError write(
        std::size_t offset,
        const void* source,
        std::size_t length) noexcept;
    [[nodiscard]] EngineError zero(std::size_t offset, std::size_t length) noexcept;
    [[nodiscard]] EngineError read(
        std::size_t offset,
        void* destination,
        std::size_t length) const noexcept;
    void reset() noexcept;

private:
    void* address_{nullptr};
    std::size_t size_{0};

    [[nodiscard]] bool contains_range(std::size_t offset, std::size_t length) const noexcept;
};

class GuestAddressSpace final {
public:
    [[nodiscard]] EngineResult<GuestMemoryRegion> reserve(
        std::size_t size,
        GuestMemoryProtection initial_protection =
            GuestMemoryProtection::Read | GuestMemoryProtection::Write) const noexcept;

    [[nodiscard]] static std::size_t page_size() noexcept;
};

}  // namespace zerodroid::userspace
