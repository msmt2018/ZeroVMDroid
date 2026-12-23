# Guest Property Service Listener

## Scope

`GuestPropertyServiceListener` owns one filesystem-backed AF_UNIX listener for
one VM instance. It accepts connections, queues them within a configured
bound, and dispatches each accepted socket to the existing
`GuestPropertyServiceConnection` through a fixed worker pool.

This is not a Host Android property service proxy. The socket path is supplied
by the VM/service owner and must resolve to the Guest's property-service
endpoint in the Host-visible Guest filesystem or mount namespace.

## Lifecycle

1. Construct the listener with an explicit socket path, nonzero VM instance
   ID, peer credential provider, daemon dispatcher, and bounded options.
2. Call `start()`. It validates the path and limits, creates a
   `SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK` socket, binds, applies the
   requested mode, and begins listening.
3. One accept thread accepts clients. Accepted descriptors are queued up to
   `maximum_pending_connections`; excess connections are closed.
4. A fixed worker pool handles one request per accepted connection. Each
   worker authenticates the peer with `SO_PEERCRED`, invokes the connection
   handler, and closes the accepted descriptor.
5. Call `stop()` or destroy the listener. The accept loop stops, queued work
   drains, workers join, the listener descriptor closes, and the socket path
   is removed only if its device/inode still match the socket created by this
   listener.

## Security and resource controls

- The socket path is explicit and VM-scoped. No Host property-service path is
  embedded or used as a fallback.
- A pre-existing filesystem entry is never unlinked to make bind succeed.
  Bind fails instead. Cleanup checks the bound socket's device/inode before
  unlinking, avoiding removal of a replacement path.
- The default socket mode is `0660`; callers should select ownership and mode
  consistent with the Guest runtime's actual UID/GID and mount policy.
- Worker count is limited to 64 and pending accepted connections to 4096;
  defaults are two workers and 32 pending connections.
- Each connection retains the connection handler's bounded message size and
  overall I/O deadline. The accept queue is separately bounded.
- The listener owns accepted descriptors. They are closed after handling or
  immediately when the queue is full.
- Stop waits for active workers to finish their current bounded connection
  operation and drains already queued descriptors before returning.

## Deliberate limitations

- This listener binds a filesystem pathname. Abstract sockets and inherited
  socket activation descriptors are not supported.
- It does not create mount namespaces, mount Guest filesystems, set SELinux
  labels, or configure socket ownership. The caller must prepare the endpoint
  directory and runtime security policy.
- `SO_PEERCRED` authenticates PID/UID/GID. SELinux peer context and
  `property_contexts` authorization remain unimplemented.
- The default authorization policy still denies all property writes.
- The listener does not claim full Android init/Bionic interoperability.
  Real Guest init integration and end-to-end tests are still required.
