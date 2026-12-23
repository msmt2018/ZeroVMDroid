# Guest Property Service Connection

## Scope

The userspace engine now has a one-request connection handler that joins the
existing property wire protocol, kernel peer credentials, authorization
dispatcher, and per-Guest property writer. It is a connection-level building
block, not a listener, accept loop, Android init replacement, or complete
Bionic integration.

## Request flow

1. The caller accepts an AF_UNIX/SOCK_STREAM connection and supplies the
   accepted descriptor plus the VM instance ID selected by trusted routing.
2. `GuestPropertyServiceConnection::handle()` reads PID/UID/GID through the
   injected `GuestPropertyPeerCredentialProvider`. Request bytes cannot set
   the peer identity or VM ID.
3. The handler reads exactly one bounded request frame. It uses a monotonic
   deadline, `poll()`, and short-read/EINTR handling. V2 lengths are checked
   against configured limits before resizing the frame buffer.
4. The complete frame and authenticated identity are passed to
   `GuestPropertyServiceDaemon::handle_request()`.
5. V2 receives the four-byte little-endian service result. V1 has no response
   payload; the caller must close the accepted connection after `handle()`
   returns, including denied requests.

## Ownership and configuration

- The accepted descriptor is borrowed. The connection object never closes it.
  The acceptor owns the descriptor and must close it after handling one request.
- The connection object does not accept a socket path, create a listener, or
  connect to the Host Android property service.
- The VM instance ID is trusted acceptor metadata. The credential provider's
  returned ID is checked against it before any request is read.
- `io_timeout` is one overall monotonic deadline for receiving and responding,
  not a timeout reset for each byte.
- `maximum_message_bytes` cannot exceed the protocol limit and bounds all
  allocations made while receiving a frame. Keep the daemon's protocol limits
  consistent with the connection's `protocol_limits`.
- V1 uses command + fixed 32-byte name + fixed 92-byte value. V2 uses command,
  name length, name bytes, value length, and value bytes, all lengths encoded
  as little-endian uint32 values.

## Failure behavior

Invalid descriptors, VM IDs, timeouts, limits, peer credentials, commands,
lengths, truncated frames, and socket I/O errors return an EngineError. No
property write is dispatched unless a complete frame and matching peer
identity have been obtained. Authorization remains fail-closed by default.
The V2 response is written only after the dispatcher returns its four-byte
service response. V1's close acknowledgement is performed by the caller.

## Deliberate limitations

- No listener lifecycle, accept-loop concurrency, socket filesystem
  permissions, endpoint creation, or service-version negotiation is provided.
- SO_PEERCRED authenticates PID/UID/GID only; SELinux security context and
  property_contexts enforcement are not implemented here.
- The default authorization policy denies all writes. A production policy
  adapter and real Guest init/Bionic interoperability tests remain required.
- Guest UID 0 is not Host root and does not grant Host capabilities.
