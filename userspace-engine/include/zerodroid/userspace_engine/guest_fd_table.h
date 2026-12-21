#pragma once

#include "zerodroid/userspace_engine/engine_types.h"

#include <cstddef>
#include <mutex>
#include <unordered_map>

namespace zerodroid::userspace {

class GuestFdTable final {
public:
    GuestFdTable() = default;
    GuestFdTable(const GuestFdTable&) = delete;
    GuestFdTable& operator=(const GuestFdTable&) = delete;
    ~GuestFdTable();

    [[nodiscard]] EngineResult<GuestFd> install(HostFd owned_host_fd, bool close_on_exec);
    [[nodiscard]] EngineResult<GuestFd> duplicate(GuestFd source, bool close_on_exec);
    [[nodiscard]] EngineResult<HostFd> lookup(GuestFd guest_fd) const;
    [[nodiscard]] EngineError close(GuestFd guest_fd);
    void close_on_exec() noexcept;
    void close_all() noexcept;
    [[nodiscard]] std::size_t size() const noexcept;

private:
    struct Entry final {
        HostFd host_fd{kInvalidHostFd};
        bool close_on_exec{false};
    };

    mutable std::mutex mutex_;
    std::unordered_map<GuestFd, Entry> entries_;
    GuestFd next_guest_fd_{0};

    [[nodiscard]] GuestFd allocate_guest_fd_locked() noexcept;
};

}  // namespace zerodroid::userspace
