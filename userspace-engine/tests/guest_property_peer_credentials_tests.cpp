#include "zerodroid/userspace_engine/guest_property_peer_credentials.h"

#include <cstdlib>
#include <cstdint>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>

namespace {

#define CHECK(condition) do { if (!(condition)) std::abort(); } while (false)

using namespace zerodroid::userspace;

class FixedGuestSecurityContextResolver final
    : public GuestPropertyPeerSecurityContextResolver {
public:
    explicit FixedGuestSecurityContextResolver(std::string context)
        : context_(std::move(context)) {}

    EngineResult<std::string> resolve_guest_security_context(
        VmInstanceId instance_id,
        std::int32_t host_pid,
        std::uint32_t host_uid,
        std::uint32_t host_gid) const override {
        if (instance_id == 0U || host_pid <= 0 || host_uid != static_cast<std::uint32_t>(::getuid()) ||
            host_gid != static_cast<std::uint32_t>(::getgid())) {
            return EngineResult<std::string>::failure(
                EngineErrorCode::PermissionDenied, "Guest process identity is not registered");
        }
        return EngineResult<std::string>::success(context_);
    }

private:
    std::string context_;
};

class FailingGuestSecurityContextResolver final
    : public GuestPropertyPeerSecurityContextResolver {
public:
    EngineResult<std::string> resolve_guest_security_context(
        VmInstanceId, std::int32_t, std::uint32_t, std::uint32_t) const override {
        return EngineResult<std::string>::failure(
            EngineErrorCode::PermissionDenied, "Guest process label is unavailable");
    }
};

void test_reads_kernel_peer_credentials() {
    int sockets[2]{-1, -1};
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);

    PosixGuestPropertyPeerCredentialProvider provider;
    const auto result = provider.read_peer_identity(sockets[0], 42U);
    CHECK(result.ok());
    CHECK(result.value.instance_id == 42U);
    CHECK(result.value.uid == static_cast<std::uint32_t>(::getuid()));
    CHECK(result.value.gid == static_cast<std::uint32_t>(::getgid()));
    CHECK(result.value.pid == static_cast<std::int32_t>(::getpid()));
    CHECK(result.value.security_context.empty());

    CHECK(::close(sockets[0]) == 0);
    CHECK(::close(sockets[1]) == 0);
}

void test_resolves_guest_security_context_from_guest_process_model() {
    FixedGuestSecurityContextResolver resolver("u:r:system_server:s0");
    PosixGuestPropertyPeerCredentialProvider provider(&resolver);
    int sockets[2]{-1, -1};
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    const auto result = provider.read_peer_identity(sockets[0], 43U);
    CHECK(result.ok());
    CHECK(result.value.security_context == "u:r:system_server:s0");
    CHECK(::close(sockets[0]) == 0);
    CHECK(::close(sockets[1]) == 0);
}

void test_guest_security_context_resolution_failure_fails_closed() {
    FailingGuestSecurityContextResolver resolver;
    PosixGuestPropertyPeerCredentialProvider provider(&resolver);
    int sockets[2]{-1, -1};
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    const auto result = provider.read_peer_identity(sockets[0], 44U);
    CHECK(!result.ok());
    CHECK(result.error.code == EngineErrorCode::PermissionDenied);
    CHECK(::close(sockets[0]) == 0);
    CHECK(::close(sockets[1]) == 0);
}

void test_invalid_guest_security_context_is_rejected() {
    FixedGuestSecurityContextResolver resolver("u:r:system_server:s0\n");
    PosixGuestPropertyPeerCredentialProvider provider(&resolver);
    int sockets[2]{-1, -1};
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    const auto result = provider.read_peer_identity(sockets[0], 45U);
    CHECK(!result.ok());
    CHECK(result.error.code == EngineErrorCode::PermissionDenied);
    CHECK(::close(sockets[0]) == 0);
    CHECK(::close(sockets[1]) == 0);
}

void test_rejects_invalid_socket_and_instance() {
    PosixGuestPropertyPeerCredentialProvider provider;
    const auto invalid_socket = provider.read_peer_identity(-1, 42U);
    CHECK(!invalid_socket.ok());
    CHECK(invalid_socket.error.code == EngineErrorCode::InvalidArgument);

    const auto invalid_instance = provider.read_peer_identity(0, 0U);
    CHECK(!invalid_instance.ok());
    CHECK(invalid_instance.error.code == EngineErrorCode::InvalidArgument);
}

}  // namespace

int main() {
    test_reads_kernel_peer_credentials();
    test_resolves_guest_security_context_from_guest_process_model();
    test_guest_security_context_resolution_failure_fails_closed();
    test_invalid_guest_security_context_is_rejected();
    test_rejects_invalid_socket_and_instance();
    return 0;
}
