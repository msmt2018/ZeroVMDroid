#include "zerodroid/userspace_engine/runtime_instance.h"

#include <utility>

namespace zerodroid::userspace {

RuntimeInstance::RuntimeInstance(
    RuntimeInstanceConfig config,
    RuntimeInstanceServices services)
    : config_(std::move(config)), services_(services) {}

RuntimeInstance::~RuntimeInstance() {
    (void)stop();
}

EngineError RuntimeInstance::prepare() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != RuntimeState::Created) {
        return EngineError{EngineErrorCode::InvalidState, "prepare requires Created state"};
    }
    if (config_.instance_id == 0 || config_.guest_root.empty() ||
        config_.writable_data_directory.empty() || config_.guest_abi != "arm64-v8a") {
        return EngineError{EngineErrorCode::InvalidArgument, "invalid runtime instance configuration"};
    }

    if (config_.property_service.has_value()) {
        if (services_.guest_files == nullptr || services_.property_writer == nullptr ||
            services_.credential_provider == nullptr) {
            return EngineError{
                EngineErrorCode::InvalidArgument,
                "property service requires GuestFileReader, GuestPropertyWriter and peer credential provider"};
        }
        if (config_.property_service->instance_id != config_.instance_id) {
            return EngineError{
                EngineErrorCode::InvalidArgument,
                "property service VM instance id does not match RuntimeInstance"};
        }

        auto created = GuestPropertyServiceRuntime::create(
            *services_.guest_files,
            *services_.property_writer,
            *services_.credential_provider,
            *config_.property_service);
        if (!created.ok()) {
            return created.error;
        }
        property_service_runtime_ = std::move(created.value);
    }

    state_ = RuntimeState::Prepared;
    return EngineError::success();
}

EngineError RuntimeInstance::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != RuntimeState::Prepared) {
        return EngineError{EngineErrorCode::InvalidState, "start requires Prepared state"};
    }
    if (property_service_runtime_ != nullptr) {
        const EngineError service_error = property_service_runtime_->start();
        if (!service_error.ok()) {
            return service_error;
        }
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

EngineError RuntimeInstance::stop() {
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

    if (property_service_runtime_ != nullptr) {
        property_service_runtime_->stop();
    }
    descriptors_.close_all();

    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_ = RuntimeState::Stopped;
    }
    return EngineError::success();
}

EngineError RuntimeInstance::fail(std::string reason) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ == RuntimeState::Stopped || state_ == RuntimeState::Stopping) {
            return EngineError{EngineErrorCode::InvalidState, "cannot fail a stopping or stopped runtime"};
        }
        failure_reason_ = std::move(reason);
        state_ = RuntimeState::Failed;
    }

    if (property_service_runtime_ != nullptr) {
        property_service_runtime_->stop();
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
