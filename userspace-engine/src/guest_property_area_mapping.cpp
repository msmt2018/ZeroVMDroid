#include "zerodroid/userspace_engine/guest_property_area_mapping.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>
#include <vector>

#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#endif
#ifndef MFD_ALLOW_SEALING
#define MFD_ALLOW_SEALING 0x0002U
#endif
#ifndef F_ADD_SEALS
#define F_ADD_SEALS 1033
#endif
#ifndef F_GET_SEALS
#define F_GET_SEALS 1034
#endif
#ifndef F_SEAL_SEAL
#define F_SEAL_SEAL 0x0001
#endif
#ifndef F_SEAL_SHRINK
#define F_SEAL_SHRINK 0x0002
#endif
#ifndef F_SEAL_GROW
#define F_SEAL_GROW 0x0004
#endif
#ifndef F_SEAL_WRITE
#define F_SEAL_WRITE 0x0008
#endif

namespace zerodroid::userspace {
namespace {

HostFd create_memfd() noexcept {
#if defined(SYS_memfd_create)
    return static_cast<HostFd>(::syscall(
        SYS_memfd_create, "zerodroid-guest-properties",
        static_cast<unsigned int>(MFD_CLOEXEC | MFD_ALLOW_SEALING)));
#else
    errno = ENOSYS;
    return kInvalidHostFd;
#endif
}

class ScopedMapping final {
public:
    ScopedMapping(void* address, std::size_t size) noexcept
        : address_(address), size_(size) {}
    ScopedMapping(const ScopedMapping&) = delete;
    ScopedMapping& operator=(const ScopedMapping&) = delete;
    ~ScopedMapping() {
        if (address_ != MAP_FAILED && address_ != nullptr) {
            static_cast<void>(::munmap(address_, size_));
        }
    }
    [[nodiscard]] void* get() const noexcept { return address_; }
private:
    void* address_{MAP_FAILED};
    std::size_t size_{0U};
};

}  // namespace

GuestPropertyAreaMapping::GuestPropertyAreaMapping(
    HostFd fd, std::size_t size) noexcept : fd_(fd), size_(size) {}

GuestPropertyAreaMapping::GuestPropertyAreaMapping(
    GuestPropertyAreaMapping&& other) noexcept
    : fd_(other.fd_), size_(other.size_) {
    other.fd_ = kInvalidHostFd;
    other.size_ = 0U;
}

GuestPropertyAreaMapping& GuestPropertyAreaMapping::operator=(
    GuestPropertyAreaMapping&& other) noexcept {
    if (this != &other) {
        reset();
        fd_ = other.fd_;
        size_ = other.size_;
        other.fd_ = kInvalidHostFd;
        other.size_ = 0U;
    }
    return *this;
}

GuestPropertyAreaMapping::~GuestPropertyAreaMapping() {
    reset();
}

EngineResult<GuestPropertyAreaMapping> GuestPropertyAreaMapping::create(
    const GuestPropertySnapshot& snapshot,
    GuestPropertyAreaImageBuilderOptions options) {
    auto image = GuestPropertyAreaImageBuilder::build(snapshot, options);
    if (!image.ok()) {
        return EngineResult<GuestPropertyAreaMapping>::failure(
            image.error.code, image.error.message);
    }
    const HostFd fd = create_memfd();
    if (fd == kInvalidHostFd) {
        return EngineResult<GuestPropertyAreaMapping>::failure(
            EngineErrorCode::ServiceUnavailable,
            std::string("memfd_create is unavailable: ") + std::strerror(errno));
    }
    if (::ftruncate(fd, static_cast<off_t>(image.value.size())) != 0) {
        const int error = errno;
        static_cast<void>(::close(fd));
        return EngineResult<GuestPropertyAreaMapping>::failure(
            EngineErrorCode::IoError,
            std::string("ftruncate property memfd failed: ") + std::strerror(error));
    }
    void* writable = ::mmap(
        nullptr, image.value.size(), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (writable == MAP_FAILED) {
        const int error = errno;
        static_cast<void>(::close(fd));
        return EngineResult<GuestPropertyAreaMapping>::failure(
            EngineErrorCode::IoError,
            std::string("mmap property memfd failed: ") + std::strerror(error));
    }
    std::memcpy(writable, image.value.data(), image.value.size());
    if (::msync(writable, image.value.size(), MS_SYNC) != 0) {
        const int error = errno;
        static_cast<void>(::munmap(writable, image.value.size()));
        static_cast<void>(::close(fd));
        return EngineResult<GuestPropertyAreaMapping>::failure(
            EngineErrorCode::IoError,
            std::string("msync property memfd failed: ") + std::strerror(error));
    }
    static_cast<void>(::munmap(writable, image.value.size()));

    constexpr int seals = F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL;
    if (::fcntl(fd, F_ADD_SEALS, seals) != 0) {
        const int error = errno;
        static_cast<void>(::close(fd));
        return EngineResult<GuestPropertyAreaMapping>::failure(
            EngineErrorCode::ServiceUnavailable,
            std::string("sealing property memfd failed: ") + std::strerror(error));
    }
    const int actual_seals = ::fcntl(fd, F_GET_SEALS);
    if (actual_seals < 0 || (actual_seals & seals) != seals) {
        const int error = errno;
        static_cast<void>(::close(fd));
        return EngineResult<GuestPropertyAreaMapping>::failure(
            EngineErrorCode::ServiceUnavailable,
            std::string("property memfd did not retain required seals: ") +
                std::strerror(error));
    }
    return EngineResult<GuestPropertyAreaMapping>::success(
        GuestPropertyAreaMapping(fd, image.value.size()));
}

bool GuestPropertyAreaMapping::valid() const noexcept {
    return fd_ != kInvalidHostFd && size_ != 0U;
}

HostFd GuestPropertyAreaMapping::descriptor() const noexcept {
    return fd_;
}

std::size_t GuestPropertyAreaMapping::size() const noexcept {
    return size_;
}

EngineResult<HostFd> GuestPropertyAreaMapping::duplicate_descriptor() const {
    if (!valid()) {
        return EngineResult<HostFd>::failure(
            EngineErrorCode::InvalidState, "property area mapping is not initialized");
    }
    const HostFd duplicate = static_cast<HostFd>(::fcntl(fd_, F_DUPFD_CLOEXEC, 0));
    if (duplicate == kInvalidHostFd) {
        return EngineResult<HostFd>::failure(
            EngineErrorCode::IoError,
            std::string("duplicating property area descriptor failed: ") +
                std::strerror(errno));
    }
    return EngineResult<HostFd>::success(duplicate);
}

void GuestPropertyAreaMapping::reset() noexcept {
    if (fd_ != kInvalidHostFd) {
        static_cast<void>(::close(fd_));
    }
    fd_ = kInvalidHostFd;
    size_ = 0U;
}

}  // namespace zerodroid::userspace
