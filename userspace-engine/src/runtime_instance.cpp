#include "zerodroid/userspace_engine/runtime_instance.h"

#include <utility>

namespace zerodroid::userspace {

RuntimeInstance::RuntimeInstance(RuntimeInstanceConfig config)
    : config_(std::move(config)) {}

EngineError RuntimeInstance::prepare() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != RuntimeState::Created) {
        return EngineError{EngineErrorCode::InvalidState, "prepare requires Created state"};
    }
    if (config_.instance_id == 0 || config_.guest_root.empty() ||
        config_.writable_data_directory.empty() || config_.guest_abi != "arm64-v8a") {
        return EngineError{EngineErrorCode::InvalidArgument, "invalid runtime instance configuration"};
    }
    state_ = RuntimeState::Prepared;
    return EngineError::success();
}

EngineError RuntimeInstance::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != RuntimeState::Prepared) {
        return EngineError{EngineErrorCode::InvalidState, "start requires Prepared state"};
    }
    state_ = RuntimeState::Running;
    return EngineError::success();
}

EngineError RuntimeInstance::pause() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != RuntimeState::Running) {
        return EngineError{EngineErrorCode::InvalidState, "pause requires Running state"};
    }
    state_ = RuntimeState::Paused;
    return EngineError::success();
}

EngineError RuntimeInstance::resume() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != RuntimeState::Paused) {
        return EngineError{EngineErrorCode::InvalidState, "resume requires Paused state"};
    }
    state_ = RuntimeState::Running;
    return EngineError::success();
}

EngineError RuntimeInstance::stop() noexcept {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ == RuntimeState::Stopped) {
            return EngineError::success();
        }
        if (state_ == RuntimeState::Stopping) {
            return EngineError{EngineErrorCode::InvalidState, "runtime is already stopping"};
        }
        state_ = RuntimeState::Stopping;
    }
    descriptors_.close_all();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_ = RuntimeState::Stopped;
    }
    return EngineError::success();
}

EngineError RuntimeInstance::fail(std::string reason) noexcept {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ == RuntimeState::Stopped || state_ == RuntimeState::Stopping) {
            return EngineError{EngineErrorCode::InvalidState, "cannot fail a stopping or stopped runtime"};
        }
        failure_reason_ = std::move(reason);
        state_ = RuntimeState::Failed;
    }
    descriptors_.close_all();
    return EngineError::success();
}

RuntimeState RuntimeInstance::state() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

VmInstanceId RuntimeInstance::instance_id() const noexcept {
    return config_.instance_id;
}

const RuntimeInstanceConfig& RuntimeInstance::config() const noexcept {
    return config_;
}

GuestFdTable& RuntimeInstance::descriptors() noexcept {
    return descriptors_;
}

}  // namespace zerodroid::userspace
