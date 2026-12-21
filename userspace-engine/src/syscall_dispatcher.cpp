#include "zerodroid/userspace_engine/syscall_dispatcher.h"

#include <utility>

namespace zerodroid::userspace {

EngineError SyscallDispatcher::register_handler(GuestSyscallNumber number, Handler handler) {
    if (!handler) {
        return EngineError{EngineErrorCode::InvalidArgument, "syscall handler must not be empty"};
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const auto result = handlers_.emplace(number, std::move(handler));
    if (!result.second) {
        return EngineError{EngineErrorCode::InvalidState, "syscall handler is already registered"};
    }
    return EngineError::success();
}

EngineResult<GuestSyscallResult> SyscallDispatcher::dispatch(
    const GuestSyscallRequest& request
) const {
    Handler handler;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = handlers_.find(request.number);
        if (it == handlers_.end()) {
            return EngineResult<GuestSyscallResult>::failure(
                EngineErrorCode::SyscallNotRegistered,
                "guest syscall has no registered compatibility handler"
            );
        }
        handler = it->second;
    }

    try {
        return EngineResult<GuestSyscallResult>::success(handler(request));
    } catch (...) {
        return EngineResult<GuestSyscallResult>::failure(
            EngineErrorCode::SyscallHandlerFailed,
            "guest syscall compatibility handler raised an exception"
        );
    }
}

bool SyscallDispatcher::contains(GuestSyscallNumber number) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return handlers_.find(number) != handlers_.end();
}

void SyscallDispatcher::clear() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    handlers_.clear();
}

}  // namespace zerodroid::userspace
