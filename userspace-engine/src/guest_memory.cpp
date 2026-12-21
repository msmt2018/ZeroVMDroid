#include "zerodroid/userspace_engine/guest_memory.h"

#include <cerrno>
#include <cstring>
#include <limits>
#include <sys/mman.h>
#include <unistd.h>
#include <utility>

namespace zerodroid::userspace {
namespace {

int native_protection(GuestMemoryProtection protection) noexcept {
    int result = PROT_NONE;
    if (has_protection(protection, GuestMemoryProtection::Read)) {
        result |= PROT_READ;
    }
    if (has_protection(protection, GuestMemoryProtection::Write)) {
        result |= PROT_WRITE;
    }
    if (has_protection(protection, GuestMemoryProtection::Execute)) {
        result |= PROT_EXEC;
    }
    return result;
}

bool is_page_aligned(std::size_t value, std::size_t page_size) noexcept {
    return page_size != 0U && value % page_size == 0U;
}

}  // namespace

GuestMemoryRegion::GuestMemoryRegion(void* address, std::size_t size) noexcept
    : address_(address), size_(size) {}

GuestMemoryRegion::GuestMemoryRegion(GuestMemoryRegion&& other) noexcept
    : address_(other.address_), size_(other.size_) {
    other.address_ = nullptr;
    other.size_ = 0U;
}

GuestMemoryRegion& GuestMemoryRegion::operator=(GuestMemoryRegion&& other) noexcept {
    if (this != &other) {
        reset();
        address_ = other.address_;
        size_ = other.size_;
        other.address_ = nullptr;
        other.size_ = 0U;
    }
    return *this;
}

GuestMemoryRegion::~GuestMemoryRegion() {
    reset();
}

bool GuestMemoryRegion::valid() const noexcept {
    return address_ != nullptr && size_ != 0U;
}

void* GuestMemoryRegion::data() noexcept {
    return address_;
}

const void* GuestMemoryRegion::data() const noexcept {
    return address_;
}

std::size_t GuestMemoryRegion::size() const noexcept {
    return size_;
}

std::uintptr_t GuestMemoryRegion::guest_base() const noexcept {
    return reinterpret_cast<std::uintptr_t>(address_);
}

bool GuestMemoryRegion::contains_range(
    std::size_t offset,
    std::size_t length) const noexcept {
    return valid() && offset <= size_ && length <= size_ - offset;
}

EngineError GuestMemoryRegion::protect(
    std::size_t offset,
    std::size_t length,
    GuestMemoryProtection protection) noexcept {
    const std::size_t page = GuestAddressSpace::page_size();
    if (!contains_range(offset, length) || length == 0U ||
        !is_page_aligned(offset, page) || !is_page_aligned(length, page)) {
        return EngineError{EngineErrorCode::InvalidArgument,
                            "memory protection range must be non-empty, in bounds and page-aligned"};
    }
    auto* target = static_cast<std::uint8_t*>(address_) + offset;
    if (::mprotect(target, length, native_protection(protection)) != 0) {
        return EngineError{EngineErrorCode::InternalError,
                            std::string("mprotect failed: ") + std::strerror(errno)};
    }
    return EngineError::success();
}

EngineError GuestMemoryRegion::write(
    std::size_t offset,
    const void* source,
    std::size_t length) noexcept {
    if ((source == nullptr && length != 0U) || !contains_range(offset, length)) {
        return EngineError{EngineErrorCode::InvalidArgument, "memory write is out of bounds"};
    }
    if (length != 0U) {
        std::memcpy(static_cast<std::uint8_t*>(address_) + offset, source, length);
    }
    return EngineError::success();
}

EngineError GuestMemoryRegion::zero(std::size_t offset, std::size_t length) noexcept {
    if (!contains_range(offset, length)) {
        return EngineError{EngineErrorCode::InvalidArgument, "memory zero is out of bounds"};
    }
    if (length != 0U) {
        std::memset(static_cast<std::uint8_t*>(address_) + offset, 0, length);
    }
    return EngineError::success();
}

EngineError GuestMemoryRegion::read(
    std::size_t offset,
    void* destination,
    std::size_t length) const noexcept {
    if ((destination == nullptr && length != 0U) || !contains_range(offset, length)) {
        return EngineError{EngineErrorCode::InvalidArgument, "memory read is out of bounds"};
    }
    if (length != 0U) {
        std::memcpy(destination,
                    static_cast<const std::uint8_t*>(address_) + offset,
                    length);
    }
    return EngineError::success();
}

void GuestMemoryRegion::reset() noexcept {
    if (address_ != nullptr && size_ != 0U) {
        static_cast<void>(::munmap(address_, size_));
    }
    address_ = nullptr;
    size_ = 0U;
}

EngineResult<GuestMemoryRegion> GuestAddressSpace::reserve(
    std::size_t size,
    GuestMemoryProtection initial_protection) const noexcept {
    const std::size_t page = page_size();
    if (size == 0U || page == 0U ||
        size > std::numeric_limits<std::size_t>::max() - (page - 1U)) {
        return EngineResult<GuestMemoryRegion>::failure(
            EngineErrorCode::InvalidArgument, "invalid guest memory reservation size");
    }
    const std::size_t rounded_size = ((size + page - 1U) / page) * page;
    void* address = ::mmap(nullptr,
                           rounded_size,
                           native_protection(initial_protection),
                           MAP_PRIVATE | MAP_ANONYMOUS,
                           -1,
                           0);
    if (address == MAP_FAILED) {
        return EngineResult<GuestMemoryRegion>::failure(
            EngineErrorCode::ResourceExhausted,
            std::string("mmap failed: ") + std::strerror(errno));
    }
    return EngineResult<GuestMemoryRegion>::success(
        GuestMemoryRegion(address, rounded_size));
}

std::size_t GuestAddressSpace::page_size() noexcept {
    const long result = ::sysconf(_SC_PAGESIZE);
    return result > 0 ? static_cast<std::size_t>(result) : 0U;
}

}  // namespace zerodroid::userspace
