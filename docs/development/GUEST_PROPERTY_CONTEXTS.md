# Guest property_contexts loading and authorization policy

## Scope

The userspace engine parses modern Android `property_contexts` declarations,
resolves property names to SELinux property labels, and validates optional
property value types. The loader reads those declarations through the Guest
filesystem abstraction. The separate authorization adapter compares resolved
contexts with explicit kernel peer UID, GID, or peer security-context
allow-lists.

This is not SELinux policy evaluation and is not a substitute for
`selinux_check_access()` or Android init permission checks.

## AOSP declaration format

Each non-comment line uses the AOSP format:

    property_name security_context [exact|prefix] [type]

Without an exact/prefix marker, the property name is a prefix. With exact, the
entire property name must match. The optional type follows the match marker
when one is present. Two-column declarations are valid untyped prefix rules.

Supported scalar types are string, bool, int, uint, double, size, and enum.
String and enum values must be valid UTF-8; enum values cannot contain
whitespace. The declaration does not contain a per-property enum allow-list.
A declaration without a type maps the property context without adding a
value-type constraint.

Comments begin with #; blank lines are ignored. Unknown tokens and more than
four columns are rejected.

Example:

    debug. u:object_r:debug_prop:s0
    debug.db. u:object_r:debuggerd_prop:s0
    ro.build.type u:object_r:build_prop:s0 exact string
    persist.feature.enabled u:object_r:feature_prop:s0 exact bool
    persist.feature.mode u:object_r:feature_prop:s0 exact enum

## Guest VFS loader

`GuestPropertyContextsLoader::load(const GuestFileReader&, options)` reads
files only through `GuestFileReader::read_file()`. The paths are absolute
paths in the Guest namespace; the loader never opens Host paths directly.

Files are queried in AOSP init order:

1. Required platform file: `/system/etc/selinux/plat_property_contexts`.
2. Optional APEX file: `/dev/selinux/apex_property_contexts`.
3. Optional system_ext file:
   `/system_ext/etc/selinux/system_ext_property_contexts`.
4. Optional vendor file: `/vendor/etc/selinux/vendor_property_contexts`.
5. Optional product file: `/product/etc/selinux/product_property_contexts`.
6. Optional ODM file: `/odm/etc/selinux/odm_property_contexts`.

Only `EngineErrorCode::FileNotFound` is treated as an absent optional
partition. Permission, I/O, resource, and all other reader failures are
propagated. A missing required platform file fails the load. An existing but
empty file is parsed as an empty declaration set; no implicit property
contexts are synthesized.

`GuestPropertyContextsLoaderOptions::maximum_partition_file_bytes` bounds
each read request. The parser's `maximum_file_bytes` bounds the aggregate
partition contents. The loader independently checks the reader's returned
vector size, so a reader that violates its requested limit fails closed.
Parser entry, line, property-name, and context limits remain in force.
Missing optional partitions are omitted from the merge input.

The loader owns each file's contents until `parse_partitions()` completes,
then returns the immutable parsed mapping. It does not mount partitions,
resolve symlinks itself, or bypass the Guest VFS implementation's path
confinement rules. The `GuestFileReader` implementation is responsible for
Guest path resolution, Guest symlink semantics, and enforcing the requested
read bound.

Partition merging uses AOSP init order: platform, APEX, system_ext, vendor,
product, then ODM. Only one input per partition is accepted. Duplicate
exact/prefix keys across the combined inputs are rejected rather than silently
allowing a later partition to replace an earlier declaration.

## Resolution

- Exact declarations take precedence over prefix declarations.
- When no exact declaration matches, the longest matching prefix wins.
- An unmapped property has no implicit default context.
- Duplicate declarations with the same exact/prefix key are rejected.

## Value validation

- string: valid UTF-8 without an embedded NUL byte.
- bool: true, false, 1, or 0.
- int: a signed 64-bit decimal integer.
- uint: an unsigned 64-bit decimal integer.
- double: a finite, fully parsed floating-point value.
- size: a non-negative decimal byte count with an optional K/M/G/T/P suffix.
- enum: one valid UTF-8 token without whitespace.

The parser defaults to 1 MiB aggregate input, 16,384 entries, 4 KiB per line,
96 bytes per property pattern, and 256 bytes per context. The loader defaults
to a 1 MiB per-partition read request.

## Authorization

`GuestPropertyContextAuthorizationPolicy` is constructed with an immutable
`GuestPropertyContexts` map and explicit access rules. Each access rule names
one resolved property context and may contain allowed kernel peer UID, GID,
and security-context values. A write is allowed when at least one configured
principal matches. A rule with all principal lists empty grants nothing.

The policy fails closed for an invalid peer identity, unmapped property,
missing access rule, or unmatched principal. A declared value-type violation
returns an InvalidArgument error; the dispatcher maps that to the protocol's
invalid-value response.

`PosixGuestPropertyPeerCredentialProvider` currently supplies PID, UID, and
GID through `SO_PEERCRED`; it does not populate `security_context`.
Therefore security-context allow-list entries cannot match until a trusted
provider obtains that label. UID/GID allow-lists apply to kernel-reported peer
credentials and are explicit engine policy, not Android SELinux domain
authorization.

## Deliberate limitations

- No SELinux policy database is loaded or evaluated.
- The loader does not claim that the loaded contexts are complete for a given
  Android release; it loads only the files present in the Guest VFS.
- No default property context is synthesized for unmapped names.
- No Android init integration, property-area ABI mapping, or full Bionic
  interoperability is implied.
- The existing daemon default remains
  `DenyAllGuestPropertyAuthorizationPolicy`. The context-backed policy is
  opt-in and must be wired by the trusted VM service owner with an explicit
  allow-list.


## Guest security-context identity boundary

`PosixGuestPropertyPeerCredentialProvider` obtains only the Host
kernel-authenticated PID/UID/GID through `SO_PEERCRED`. Those values
must not be interpreted as a Guest SELinux domain, and `SO_PEERSEC`
must not be used as a substitute: it reports the Host kernel's peer security
label, not the Guest process label maintained by this userspace runtime.

When Guest-domain authorization is required, the VM owner may inject a
`GuestPropertyPeerSecurityContextResolver`. The resolver maps the
authenticated socket peer and VM instance to a Guest security context using
the engine's trusted Guest process/security metadata. The provider validates
that the returned label is non-empty, bounded to 256 printable ASCII bytes,
and contains no whitespace or control characters. Resolver errors and invalid
labels fail closed. Without a resolver, `security_context` remains
empty and only explicitly configured UID/GID rules can match.

The resolver is an identity adapter, not SELinux policy evaluation. It does
not load policy binaries, compute type transitions, evaluate allow rules, or
replace Android init's property permission checks. A production resolver must
be backed by a trusted per-VM process identity table; it must never infer a
Guest domain from a Host UID/GID alone.
