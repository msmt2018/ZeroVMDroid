#include "zerodroid/userspace_engine/guest_fd_table.h"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <utility>
#include <unordered_map>

namespace zerodroid::userspace {

GuestFdTable::~GuestFdTable() {
    close_all();
}

GuestFd GuestFdTable::allocate_guest_fd_locked() noexcept {
    constexpr GuestFd kMaximumGuestFd = 1'048'575;
    const GuestFd first_candidate = next_guest_fd_;

    do {
        const GuestFd candidate = next_guest_fd_;
        next_guest_fd_ = (next_guest_fd_ >= kMaximumGuestFd) ? 0 : next_guest_fd_ + 1;
        if (entries_.find(candidate) == entries_.end()) {
            return candidate;
        }
    } while (next_guest_fd_ != first_candidate);

    return kInvalidGuestFd;
}

EngineResult<GuestFd> GuestFdTable::install(HostFd owned_host_fd, bool close_on_exec_flag) {
    if (owned_host_fd < 0) {
        return EngineResult<GuestFd>::failure(
            EngineErrorCode::InvalidArgument,
            "install requires a valid owned host file descriptor"
        );
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const GuestFd guest_fd = allocate_guest_fd_locked();
    if (guest_fd == kInvalidGuestFd) {
        return EngineResult<GuestFd>::failure(
            EngineErrorCode::ResourceExhausted,
            "guest descriptor table is full; caller retains host descriptor ownership"
        );
    }

    try {
        entries_.emplace(guest_fd, Entry{owned_host_fd, close_on_exec_flag});
    } catch (...) {
        return EngineResult<GuestFd>::failure(
            EngineErrorCode::ResourceExhausted,
            "unable to allocate guest descriptor entry; caller retains host descriptor ownership"
        );
    }

    return EngineResult<GuestFd>::success(guest_fd);
}

EngineResult<GuestFd> GuestFdTable::duplicate(GuestFd source, bool close_on_exec_flag) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto source_it = entries_.find(source);
    if (source_it == entries_.end()) {
        return EngineResult<GuestFd>::failure(
            EngineErrorCode::DescriptorNotFound,
            "source guest descriptor does not exist"
        );
    }

    const int duplicated_fd = ::fcntl(source_it->second.host_fd, F_DUPFD_CLOEXEC, 0);
    if (duplicated_fd < 0) {
        return EngineResult<GuestFd>::failure(
            EngineErrorCode::DescriptorOperationFailed,
            "host descriptor duplication failed"
        );
    }

    const GuestFd guest_fd = allocate_guest_fd_locked();
    if (guest_fd == kInvalidGuestFd) {
        static_cast<void>(::close(duplicated_fd));
        return EngineResult<GuestFd>::failure(
            EngineErrorCode::ResourceExhausted,
            "guest descriptor table is full"
        );
    }

    try {
        entries_.emplace(guest_fd, Entry{duplicated_fd, close_on_exec_flag});
    } catch (...) {
        static_cast<void>(::close(duplicated_fd));
        return EngineResult<GuestFd>::failure(
            EngineErrorCode::ResourceExhausted,
            "unable to allocate duplicated guest descriptor entry"
        );
    }

    return EngineResult<GuestFd>::success(guest_fd);
}

EngineResult<HostFd> GuestFdTable::lookup(GuestFd guest_fd) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = entries_.find(guest_fd);
    if (it == entries_.end()) {
        return EngineResult<HostFd>::failure(
            EngineErrorCode::DescriptorNotFound,
            "guest descriptor does not exist"
        );
    }
    return EngineResult<HostFd>::success(it->second.host_fd);
}

EngineError GuestFdTable::close(GuestFd guest_fd) {
    HostFd host_fd = kInvalidHostFd;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = entries_.find(guest_fd);
        if (it == entries_.end()) {
            return EngineError{EngineErrorCode::DescriptorNotFound, "guest descriptor does not exist"};
        }
        host_fd = it->second.host_fd;
        entries_.erase(it);
    }

    if (::close(host_fd) != 0 && errno != EINTR) {
        return EngineError{EngineErrorCode::DescriptorOperationFailed, "host descriptor close failed"};
    }
    return EngineError::success();
}

void GuestFdTable::close_on_exec() noexcept {
    for (;;) {
        HostFd host_fd = kInvalidHostFd;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto it = std::find_if(
                entries_.begin(),
                entries_.end(),
                [](const auto& entry) { return entry.second.close_on_exec; }
            );
            if (it == entries_.end()) {
                break;
            }
            host_fd = it->second.host_fd;
            entries_.erase(it);
        }
        if (host_fd >= 0) {
            static_cast<void>(::close(host_fd));
        }
    }
}

void GuestFdTable::close_all() noexcept {
    std::unordered_map<GuestFd, Entry> detached;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        detached.swap(entries_);
    }
    for (const auto& entry : detached) {
        if (entry.second.host_fd >= 0) {
            static_cast<void>(::close(entry.second.host_fd));
        }
    }
}

std::size_t GuestFdTable::size() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

}  // namespace zerodroid::userspace
