#include "zerodroid/userspace_engine/guest_property_service_runtime.h"

#include <utility>

namespace zerodroid::userspace {

GuestPropertyServiceRuntime::GuestPropertyServiceRuntime(
    GuestPropertyServiceRuntimeConfig config,
    std::unique_ptr<GuestPropertyContextAuthorizationPolicy> authorization,
    GuestPropertyWriter& writer,
    const GuestPropertyPeerCredentialProvider& credential_provider)
    : instance_id_(config.instance_id),
      authorization_(std::move(authorization)) {
    daemon_ = std::make_unique<GuestPropertyServiceDaemon>(
        instance_id_, *authorization_, writer, config.protocol_limits);
    listener_ = std::make_unique<GuestPropertyServiceListener>(
        std::move(config.socket_path), instance_id_, credential_provider,
        *daemon_, config.listener_options);
}

EngineResult<std::unique_ptr<GuestPropertyServiceRuntime>>
GuestPropertyServiceRuntime::create(
    const GuestFileReader& guest_files,
    GuestPropertyWriter& writer,
    const GuestPropertyPeerCredentialProvider& credential_provider,
    GuestPropertyServiceRuntimeConfig config) {
    if (config.instance_id == 0U || config.socket_path.empty() ||
        config.socket_path.front() != '/') {
        return EngineResult<std::unique_ptr<GuestPropertyServiceRuntime>>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property service runtime requires a VM id and absolute socket path");
    }

    auto contexts = GuestPropertyContextsLoader::load(
        guest_files, config.loader_options);
    if (!contexts.ok()) {
        return EngineResult<std::unique_ptr<GuestPropertyServiceRuntime>>::failure(
            contexts.error.code,
            "Guest property service authorization initialization failed: " +
                contexts.error.message);
    }

    auto authorization =
        std::make_unique<GuestPropertyContextAuthorizationPolicy>(
            std::move(contexts.value), std::move(config.access_rules));

    auto runtime = std::unique_ptr<GuestPropertyServiceRuntime>(
        new GuestPropertyServiceRuntime(
            std::move(config), std::move(authorization), writer,
            credential_provider));
    return EngineResult<std::unique_ptr<GuestPropertyServiceRuntime>>::success(
        std::move(runtime));
}

GuestPropertyServiceRuntime::~GuestPropertyServiceRuntime() {
    stop();
}

EngineError GuestPropertyServiceRuntime::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (started_) {
        return EngineError{
            EngineErrorCode::InvalidState,
            "Guest property service runtime is already started"};
    }
    auto result = listener_->start();
    if (!result.ok()) {
        return result.error;
    }
    started_ = true;
    return EngineError::success();
}

void GuestPropertyServiceRuntime::stop() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (listener_) {
        listener_->stop();
    }
    started_ = false;
}

bool GuestPropertyServiceRuntime::is_running() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return started_ && listener_ && listener_->is_running();
}

VmInstanceId GuestPropertyServiceRuntime::instance_id() const noexcept {
    return instance_id_;
}

}  // namespace zerodroid::userspace
