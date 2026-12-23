#include "zerodroid/userspace_engine/guest_property_service_listener.h"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <system_error>
#include <utility>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace zerodroid::userspace {
namespace {

class UniqueFd final {
public:
    explicit UniqueFd(const int fd = -1) noexcept : fd_(fd) {}
    ~UniqueFd() { reset(); }

    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;

    [[nodiscard]] int get() const noexcept { return fd_; }
    [[nodiscard]] int release() noexcept {
        const int fd = fd_;
        fd_ = -1;
        return fd;
    }
    void reset(const int fd = -1) noexcept {
        if (fd_ >= 0) {
            (void)::close(fd_);
        }
        fd_ = fd;
    }

private:
    int fd_;
};

void unlink_socket_if_unchanged(
    const std::string& path,
    const struct stat& original_status) noexcept {
    struct stat current_status {};
    if (::lstat(path.c_str(), &current_status) == 0 &&
        S_ISSOCK(current_status.st_mode) &&
        current_status.st_dev == original_status.st_dev &&
        current_status.st_ino == original_status.st_ino) {
        (void)::unlink(path.c_str());
    }
}

EngineError system_error(const char* operation) {
    return EngineError{
        EngineErrorCode::IoError,
        std::string(operation) + ": " + std::strerror(errno)};
}

bool valid_options(
    const std::string& path,
    const VmInstanceId instance_id,
    const GuestPropertyServiceListenerOptions& options) noexcept {
    return !path.empty() &&
        path.front() == '/' &&
        path.find('\0') == std::string::npos &&
        path.size() < sizeof(sockaddr_un::sun_path) &&
        instance_id != 0U &&
        options.listen_backlog > 0 &&
        options.worker_count > 0U &&
        options.worker_count <= 64U &&
        options.maximum_pending_connections > 0U &&
        options.maximum_pending_connections <= 4096U &&
        options.socket_mode <= 0777U;
}

}  // namespace

GuestPropertyServiceListener::GuestPropertyServiceListener(
    std::string socket_path,
    const VmInstanceId instance_id,
    const GuestPropertyPeerCredentialProvider& credential_provider,
    GuestPropertyServiceDaemon& daemon,
    const GuestPropertyServiceListenerOptions options)
    : socket_path_(std::move(socket_path)),
      instance_id_(instance_id),
      credential_provider_(credential_provider),
      daemon_(daemon),
      options_(options) {}

GuestPropertyServiceListener::~GuestPropertyServiceListener() {
    stop();
}

EngineResult<bool> GuestPropertyServiceListener::start() {
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    if (running_) {
        return EngineResult<bool>::success(true);
    }
    if (!valid_options(socket_path_, instance_id_, options_) ||
        options_.connection_options.io_timeout.count() <= 0 ||
        options_.connection_options.maximum_message_bytes < 4U ||
        options_.connection_options.maximum_message_bytes >
            options_.connection_options.protocol_limits.maximum_message_bytes) {
        return EngineResult<bool>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property listener path, VM ID, worker limits, or connection limits are invalid");
    }

    UniqueFd socket_fd(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (socket_fd.get() < 0) {
        return EngineResult<bool>::failure(
            EngineErrorCode::IoError, system_error("create Guest property listener").message);
    }

    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, socket_path_.c_str(), socket_path_.size() + 1U);
    const socklen_t address_length = static_cast<socklen_t>(
        offsetof(sockaddr_un, sun_path) + socket_path_.size() + 1U);
    if (::bind(
            socket_fd.get(),
            reinterpret_cast<const sockaddr*>(&address),
            address_length) != 0) {
        return EngineResult<bool>::failure(
            EngineErrorCode::IoError, system_error("bind Guest property listener").message);
    }

    struct stat socket_status {};
    if (::lstat(socket_path_.c_str(), &socket_status) != 0 ||
        !S_ISSOCK(socket_status.st_mode)) {
        const EngineError error = system_error("inspect bound Guest property socket");
        return EngineResult<bool>::failure(error.code, error.message);
    }
    if (::chmod(socket_path_.c_str(), static_cast<mode_t>(options_.socket_mode)) != 0) {
        const EngineError error = system_error("set Guest property socket permissions");
        unlink_socket_if_unchanged(socket_path_, socket_status);
        return EngineResult<bool>::failure(error.code, error.message);
    }
    if (::listen(socket_fd.get(), options_.listen_backlog) != 0) {
        const EngineError error = system_error("listen on Guest property socket");
        unlink_socket_if_unchanged(socket_path_, socket_status);
        return EngineResult<bool>::failure(error.code, error.message);
    }

    listener_fd_ = socket_fd.release();
    socket_device_ = static_cast<std::uint64_t>(socket_status.st_dev);
    socket_inode_ = static_cast<std::uint64_t>(socket_status.st_ino);
    owns_socket_path_ = true;
    stop_requested_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> queue_lock(queue_mutex_);
        workers_stopping_ = false;
        pending_connections_.clear();
    }

    try {
        workers_.reserve(options_.worker_count);
        for (std::size_t index = 0U; index < options_.worker_count; ++index) {
            workers_.emplace_back(&GuestPropertyServiceListener::worker_loop, this);
        }
        accept_thread_ = std::thread(&GuestPropertyServiceListener::accept_loop, this);
    } catch (const std::system_error& error) {
        stop_requested_.store(true, std::memory_order_release);
        {
            std::lock_guard<std::mutex> queue_lock(queue_mutex_);
            workers_stopping_ = true;
        }
        queue_changed_.notify_all();
        for (std::thread& worker : workers_) {
            if (worker.joinable()) {
                worker.join();
            }
        }
        workers_.clear();
        close_listener_and_unlink();
        return EngineResult<bool>::failure(
            EngineErrorCode::ResourceExhausted,
            std::string("cannot start Guest property listener threads: ") + error.what());
    } catch (...) {
        stop_requested_.store(true, std::memory_order_release);
        {
            std::lock_guard<std::mutex> queue_lock(queue_mutex_);
            workers_stopping_ = true;
        }
        queue_changed_.notify_all();
        for (std::thread& worker : workers_) {
            if (worker.joinable()) {
                worker.join();
            }
        }
        workers_.clear();
        close_listener_and_unlink();
        return EngineResult<bool>::failure(
            EngineErrorCode::ResourceExhausted,
            "cannot allocate Guest property listener threads");
    }

    running_ = true;
    return EngineResult<bool>::success(true);
}

void GuestPropertyServiceListener::stop() noexcept {
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    if (!running_ && listener_fd_ < 0 && workers_.empty() && !accept_thread_.joinable()) {
        return;
    }

    stop_requested_.store(true, std::memory_order_release);
    if (accept_thread_.joinable()) {
        accept_thread_.join();
    }

    {
        std::lock_guard<std::mutex> queue_lock(queue_mutex_);
        workers_stopping_ = true;
    }
    queue_changed_.notify_all();
    for (std::thread& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
    workers_.clear();
    close_listener_and_unlink();
    running_ = false;
}

bool GuestPropertyServiceListener::is_running() const noexcept {
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    return running_;
}

void GuestPropertyServiceListener::accept_loop() noexcept {
    while (!stop_requested_.load(std::memory_order_acquire)) {
        pollfd descriptor{};
        descriptor.fd = listener_fd_;
        descriptor.events = POLLIN;
        const int ready = ::poll(&descriptor, 1U, 100);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (ready == 0) {
            continue;
        }
        if ((descriptor.revents & (POLLERR | POLLNVAL)) != 0) {
            break;
        }
        if ((descriptor.revents & POLLIN) == 0) {
            continue;
        }

        for (;;) {
            const int accepted = ::accept4(
                listener_fd_, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
            if (accepted < 0) {
                if (errno == EINTR) {
                    continue;
                }
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                }
                if (stop_requested_.load(std::memory_order_acquire)) {
                    return;
                }
                break;
            }

            bool queued = false;
            {
                std::lock_guard<std::mutex> queue_lock(queue_mutex_);
                if (!workers_stopping_ &&
                    pending_connections_.size() < options_.maximum_pending_connections) {
                    try {
                        pending_connections_.push_back(accepted);
                        queued = true;
                    } catch (...) {
                        queued = false;
                    }
                }
            }
            if (queued) {
                queue_changed_.notify_one();
            } else {
                (void)::close(accepted);
            }
            if (stop_requested_.load(std::memory_order_acquire)) {
                return;
            }
        }
    }
}

void GuestPropertyServiceListener::worker_loop() noexcept {
    for (;;) {
        int accepted_fd = -1;
        {
            std::unique_lock<std::mutex> queue_lock(queue_mutex_);
            queue_changed_.wait(queue_lock, [this]() {
                return workers_stopping_ || !pending_connections_.empty();
            });
            if (pending_connections_.empty()) {
                if (workers_stopping_) {
                    return;
                }
                continue;
            }
            accepted_fd = pending_connections_.front();
            pending_connections_.pop_front();
        }

        GuestPropertyServiceConnection connection(
            accepted_fd,
            instance_id_,
            credential_provider_,
            daemon_,
            options_.connection_options);
        try {
            (void)connection.handle();
        } catch (...) {
            // A malformed peer must not terminate the listener worker pool.
        }
        (void)::close(accepted_fd);
    }
}

void GuestPropertyServiceListener::close_listener_and_unlink() noexcept {
    if (listener_fd_ >= 0) {
        (void)::close(listener_fd_);
        listener_fd_ = -1;
    }
    if (!owns_socket_path_) {
        return;
    }

    struct stat current_status {};
    if (::lstat(socket_path_.c_str(), &current_status) == 0 &&
        S_ISSOCK(current_status.st_mode) &&
        static_cast<std::uint64_t>(current_status.st_dev) == socket_device_ &&
        static_cast<std::uint64_t>(current_status.st_ino) == socket_inode_) {
        (void)::unlink(socket_path_.c_str());
    }
    owns_socket_path_ = false;
    socket_device_ = 0U;
    socket_inode_ = 0U;
}

}  // namespace zerodroid::userspace
