#pragma once

#include "zerodroid/userspace_engine/guest_property_service_connection.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace zerodroid::userspace {

struct GuestPropertyServiceListenerOptions final {
    std::uint32_t socket_mode{0660U};
    int listen_backlog{16};
    std::size_t worker_count{2U};
    std::size_t maximum_pending_connections{32U};
    GuestPropertyServiceConnectionOptions connection_options{};
};

// Owns one VM-scoped AF_UNIX listener and a bounded worker queue.
// Existing filesystem entries are never unlinked to make room for the socket.
// Accepted descriptors are owned by the listener and closed after one request.
class GuestPropertyServiceListener final {
public:
    GuestPropertyServiceListener(
        std::string socket_path,
        VmInstanceId instance_id,
        const GuestPropertyPeerCredentialProvider& credential_provider,
        GuestPropertyServiceDaemon& daemon,
        GuestPropertyServiceListenerOptions options = {});

    ~GuestPropertyServiceListener();

    GuestPropertyServiceListener(const GuestPropertyServiceListener&) = delete;
    GuestPropertyServiceListener& operator=(const GuestPropertyServiceListener&) = delete;
    GuestPropertyServiceListener(GuestPropertyServiceListener&&) = delete;
    GuestPropertyServiceListener& operator=(GuestPropertyServiceListener&&) = delete;

    [[nodiscard]] EngineResult<bool> start();
    void stop() noexcept;
    [[nodiscard]] bool is_running() const noexcept;

private:
    void accept_loop() noexcept;
    void worker_loop() noexcept;
    void close_listener_and_unlink() noexcept;

    const std::string socket_path_;
    const VmInstanceId instance_id_;
    const GuestPropertyPeerCredentialProvider& credential_provider_;
    GuestPropertyServiceDaemon& daemon_;
    const GuestPropertyServiceListenerOptions options_;

    mutable std::mutex lifecycle_mutex_;
    mutable std::mutex queue_mutex_;
    std::condition_variable queue_changed_;
    std::deque<int> pending_connections_;
    std::vector<std::thread> workers_;
    std::thread accept_thread_;
    std::atomic<bool> stop_requested_{false};
    bool workers_stopping_{false};
    bool running_{false};
    int listener_fd_{-1};
    std::uint64_t socket_device_{0U};
    std::uint64_t socket_inode_{0U};
    bool owns_socket_path_{false};
};

}  // namespace zerodroid::userspace
