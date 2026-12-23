# Guest Property Service Runtime

## Purpose

`GuestPropertyServiceRuntime` is the VM-scoped composition root for the
property service. It loads property context declarations from the Guest VFS,
constructs the explicit context/peer authorization policy, then owns the
protocol dispatcher and AF_UNIX listener.

## Initialization order

The VM/service owner must call `GuestPropertyServiceRuntime::create()` only
after the Guest VFS mounts are ready and before publishing the property socket
endpoint. The supplied `GuestFileReader` is used synchronously during creation;
no Host path or Host property-service fallback is involved.

Creation fails if the required platform declaration file is missing, if any
non-optional Guest VFS read fails, or if parsing/limits fail. Only
`FileNotFound` for optional APEX/system_ext/vendor/product/odm files is
ignored by the loader. No listener is created or started on initialization
failure.

The caller supplies explicit `GuestPropertyContextAccessRule` entries. An
empty rule set grants no writes. The policy is an application-level allow-list
based on authenticated socket peer credentials and parsed property context
labels; it is not SELinux enforcement. The current POSIX credential provider
does not supply a SELinux security context.

## Ownership and lifecycle

The runtime owns, in dependency order, the authorization policy, dispatcher,
and listener. The writer and peer-credential provider are borrowed references
and must outlive the runtime. The Guest file reader need only outlive the
synchronous `create()` call.

Call `start()` to bind and launch the VM-scoped listener. Repeated start calls
fail with `InvalidState`. `stop()` is idempotent; destruction stops the
listener before releasing the dispatcher and policy.

This component is not yet automatically wired into `RuntimeInstance`.
That class currently has no Guest VFS mount lifecycle or property-service
configuration contract. The VM owner must currently invoke this runtime at
the documented post-mount/pre-publication stage.
