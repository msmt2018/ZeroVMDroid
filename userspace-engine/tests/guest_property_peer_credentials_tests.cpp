#include "zerodroid/userspace_engine/guest_property_peer_credentials.h"

#include <cstdlib>
#include <cstdint>
#include <sys/socket.h>
#include <unistd.h>

namespace {

#define CHECK(condition) do { if (!(condition)) std::abort(); } while (false)

using namespace zerodroid::userspace;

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
    test_rejects_invalid_socket_and_instance();
    return 0;
}
