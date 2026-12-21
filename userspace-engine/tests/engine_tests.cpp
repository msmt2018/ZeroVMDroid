#include "zerodroid/userspace_engine/guest_fd_table.h"
#include "zerodroid/userspace_engine/runtime_instance.h"
#include "zerodroid/userspace_engine/syscall_dispatcher.h"

#include <cassert>
#include <cstdint>
#include <fcntl.h>
#include <unistd.h>

using namespace zerodroid::userspace;

int main() {
    RuntimeInstance runtime(RuntimeInstanceConfig{
        1,
        "/guest/system",
        "/data/user/0/zerodroid/instances/1",
        35,
        "arm64-v8a"
    });

    assert(runtime.state() == RuntimeState::Created);
    assert(runtime.prepare().ok());
    assert(runtime.state() == RuntimeState::Prepared);
    assert(runtime.start().ok());
    assert(runtime.pause().ok());
    assert(runtime.resume().ok());
    assert(runtime.stop().ok());
    assert(runtime.state() == RuntimeState::Stopped);

    GuestFdTable descriptors;
    int pipe_fds[2] = {-1, -1};
    assert(::pipe(pipe_fds) == 0);

    const auto guest_fd = descriptors.install(pipe_fds[0], true);
    assert(guest_fd.ok());
    assert(descriptors.size() == 1);

    const auto duplicate_fd = descriptors.duplicate(guest_fd.value, false);
    assert(duplicate_fd.ok());
    assert(descriptors.size() == 2);
    assert(descriptors.lookup(duplicate_fd.value).ok());
    assert(descriptors.close(guest_fd.value).ok());
    assert(descriptors.size() == 1);
    assert(descriptors.close(duplicate_fd.value).ok());
    assert(descriptors.size() == 0);
    static_cast<void>(::close(pipe_fds[1]));

    SyscallDispatcher dispatcher;
    const EngineError registration = dispatcher.register_handler(
        64,
        [](const GuestSyscallRequest& request) {
            return GuestSyscallResult{
                static_cast<std::int64_t>(request.arguments[0]),
                0
            };
        }
    );
    assert(registration.ok());

    GuestSyscallRequest request{};
    request.number = 64;
    request.arguments[0] = 123;
    const auto response = dispatcher.dispatch(request);
    assert(response.ok());
    assert(response.value.value == 123);
    assert(dispatcher.contains(64));

    GuestSyscallRequest unknown{};
    unknown.number = 999999;
    assert(!dispatcher.dispatch(unknown).ok());

    return 0;
}
