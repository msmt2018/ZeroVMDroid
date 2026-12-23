# Guest property_contexts and authorization policy

## Scope

The userspace engine contains a bounded parser for modern Android
property_contexts declarations and a separate authorization policy that
consumes resolved property contexts.

The parser resolves property names to SELinux property labels and validates
optional property value types. The authorization adapter compares the
resolved target context with explicit kernel peer UID, GID, or peer
security-context allow-lists. It does not load or execute SELinux policy and
is not a substitute for selinux_check_access() or Android init permission
checks.

## AOSP declaration format

Each non-comment line uses the AOSP format:

    property_name security_context [exact|prefix] [type]

Without exact, the property name is a prefix. With exact, the entire property
name must match. The optional type follows the exact marker when one is
present. Two-column declarations are valid untyped prefix rules.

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

## Resolution

- Exact declarations take precedence over prefix declarations.
- When no exact declaration matches, the longest matching prefix wins.
- An unmapped property has no implicit default context and is denied by the
  context-backed authorization policy.
- Duplicate declarations with the same exact/prefix key are rejected.
- Partition-file merging is a separate operation and must define an explicit
  conflict policy; this parser does not silently override duplicate entries.

## Partition aggregation

`parse_partitions()` accepts already-read partition file contents and combines
them in AOSP init order: platform, APEX, system_ext, vendor, product, then ODM.
The caller remains responsible for resolving the Guest filesystem paths and
reading the files. This API does not access Host paths or mount namespaces.

Only one input per partition is accepted. Duplicate exact/prefix keys across
the combined inputs are rejected, matching AOSP's property-info trie builder
collision behavior rather than silently allowing a later partition to replace
an earlier declaration. Missing partition files are represented by omitting
that partition from the input list. The aggregate byte limit applies to the
combined contents.

## Value validation

- string: valid UTF-8 without an embedded NUL byte.
- bool: true, false, 1, or 0.
- int: a signed 64-bit decimal integer.
- uint: an unsigned 64-bit decimal integer.
- double: a finite, fully parsed floating-point value.
- size: a non-negative decimal byte count with an optional K/M/G/T/P suffix.
- enum: one valid UTF-8 token without whitespace.

The parser applies bounded input limits: 1 MiB per input, 16,384 entries,
4 KiB per line, 96 bytes per property pattern, and 256 bytes per context by
default.

## Authorization

GuestPropertyContextAuthorizationPolicy is constructed with an immutable
GuestPropertyContexts map and explicit access rules. Each access rule names
one resolved property context and may contain allowed kernel peer UID, GID,
and security-context values. A write is allowed when at least one configured
principal matches. A rule with all principal lists empty grants nothing.

The policy fails closed for an invalid peer identity, unmapped property,
missing access rule, or unmatched principal. A declared value-type violation
returns an InvalidArgument error; the dispatcher maps that to the protocol's
invalid-value response.

PosixGuestPropertyPeerCredentialProvider currently supplies PID, UID, and
GID through SO_PEERCRED; it does not populate security_context. Therefore
security-context allow-list entries cannot match until a trusted provider
obtains that label. UID/GID allow-lists apply to kernel-reported peer
credentials and are explicit engine policy, not Android SELinux domain
authorization.

## Deliberate limitations

- No SELinux policy database is loaded or evaluated.
- No property_contexts files are merged across system, system_ext, vendor,
  product, or odm partitions by this component.
- No default property context is synthesized for unmapped names.
- No Android init integration, property-area ABI mapping, or full Bionic
  interoperability is implied.
- The existing daemon default remains DenyAllGuestPropertyAuthorizationPolicy.
  The context-backed policy is opt-in and must be wired by the trusted VM
  service owner with an explicit allow-list.
