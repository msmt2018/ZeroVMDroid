# Guest Property Service Runtime

## Purpose

`GuestPropertyServiceRuntime` is the VM-scoped composition root for the
property service. It loads property context declarations from the Guest VFS,
constructs the explicit context/peer authorization policy, then owns the
protocol dispatcher and AF_UNIX listener.

## Initialization order

The VM/service owner must make the Guest VFS readable before
`RuntimeInstance::prepare()`. When property service configuration is present,
`RuntimeInstance` calls `GuestPropertyServiceRuntime::create()` during
`prepare()`; the supplied `GuestFileReader` is used synchronously during
creation. The caller must provide a reader backed by the mounted Guest VFS.
No Host path or Host property-service fallback is involved.

Creation fails if the required platform declaration file is missing, if any
non-optional Guest VFS read fails, or if parsing/limits fail. Only
`FileNotFound` for optional APEX/system_ext/vendor/product/odm files is
ignored by the loader. No listener is created or started on initialization
failure.

The property-service VM instance ID must equal `RuntimeInstanceConfig::instance_id`.
The caller supplies explicit `GuestPropertyContextAccessRule` entries. An
empty rule set grants no writes. The policy is an application-level allow-list
based on authenticated socket peer credentials and parsed property context
labels; it is not SELinux enforcement. The current POSIX credential provider
does not supply a SELinux security context.

## RuntimeInstance integration

Property service integration is opt-in through
`RuntimeInstanceConfig::property_service`. The caller also passes
`RuntimeInstanceServices` containing:

- `GuestFileReader`: borrowed and required only for the synchronous
  `prepare()` creation step.
- `GuestPropertyWriter`: borrowed and must outlive `RuntimeInstance`.
- `GuestPropertyPeerCredentialProvider`: borrowed and must outlive
  `RuntimeInstance`.

If property service configuration is absent, the existing RuntimeInstance
state lifecycle is unchanged. If configured, `prepare()` loads policy and
constructs the VM-scoped service; `start()` starts its listener before the
instance transitions to Running. A listener startup failure is returned and
the instance remains Prepared. `stop()` and `fail()` stop the property
listener before closing Guest descriptors. Destruction invokes `stop()`.

The VM owner remains responsible for mounting and populating the Guest VFS
before calling `prepare()`. RuntimeInstance does not mount partitions,
construct a Guest VFS, or infer Host filesystem paths. The socket path must
remain private to the VM/service owner until `start()` succeeds; only then
should the endpoint be published to Guest processes.

## Ownership and lifecycle

The runtime owns, in dependency order, the authorization policy, dispatcher,
and listener. The writer and peer-credential provider are borrowed references
and must outlive the runtime. The Guest file reader need only outlive the
synchronous `create()` call.

Calling `start()` a second time fails with `InvalidState`. The runtime's
`stop()` is idempotent; destruction stops the listener before releasing the
dispatcher and policy. Pausing a RuntimeInstance does not stop the property
listener; the service remains available until `stop()` or `fail()`.

## Security boundary

The authorization adapter is not SELinux enforcement. SO_PEERCRED supplies
PID/UID/GID only; the current provider does not obtain a kernel SELinux
security context. The service does not claim full Bionic `prop_area`
interoperability or Android init property-service integration.
