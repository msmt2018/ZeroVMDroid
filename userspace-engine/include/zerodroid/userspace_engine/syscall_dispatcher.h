#pragma once

#include "zerodroid/userspace_engine/engine_types.h"

#include <functional>
#include <mutex>
#include <unordered_map>

namespace zerodroid::userspace {

class SyscallDispatcher final {
public:
    using Handler = std::function<GuestSyscallResult(const GuestSyscallRequest&)>;

    [[nodiscard]] EngineError register_handler(GuestSyscallNumber number, Handler handler);
    [[nodiscard]] EngineResult<GuestSyscallResult> dispatch(const GuestSyscallRequest& request) const;
    [[nodiscard]] bool contains(GuestSyscallNumber number) const noexcept;
    void clear() noexcept;

private:
    mutable std::mutex mutex_;
    std::unordered_map<GuestSyscallNumber, Handler> handlers_;
};

}  // namespace zerodroid::userspace
