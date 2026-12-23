# Guest property_contexts and authorization policy

## Scope

The userspace engine now has a bounded parser for the modern Android
property_contexts declaration format and a separate authorization policy
that consumes its resolved property contexts.

The parser performs two jobs:

1. Resolve a property name to its declared SELinux property context.
2. Validate the value against the optional declared property type.

The authorization adapter then compares that resolved target context with
explicitly configured kernel peer UID, GID, or peer security-context allow-lists.
It does not load or execute SELinux policy and is not a substitute for
selinux_check_access() or Android init's property permission checks.

## Supported declaration format

Each non-comment line must use:

    property_name security_context exact [type]
    property_name_prefix security_context prefix [type]

Supported types are string, bool, int, uint, double, and
enum value1 value2 .... An enum must contain at least one distinct value.
A declaration without a type maps the property context but does not add a
value-type constraint.

The parser deliberately requires the explicit exact or prefix operation.
It does not accept the legacy two-column form, wildcard expressions, or
unknown type tokens. Comments begin with #; blank lines are ignored.

Example:

    debug. u:object_r:debug_prop:s0 prefix string
    debug.db. u:object_r:debuggerd_prop:s0 prefix
    ro.build.type u:object_r:build_prop:s0 exact string
    persist.feature.enabled u:object_r:feature_prop:s0 exact bool
    persist.feature.mode u:object_r:feature_prop:s0 exact enum on off unknown

## Resolution

- Exact declarations take precedence over all prefix declarations.
- When no exact declaration matches, the longest matching prefix wins.
- An unmapped property has no implicit default context and is denied by the
  context-backed authorization policy.
- Duplicate declarations with the same match operation and property pattern
  are rejected. Callers that load multiple partition files must define an
  explicit merge/override stage; this parser does not silently choose a
  partition precedence.

## Value validation

- string: valid UTF-8 without an embedded NUL byte.
- bool: true, false, 1, or 0.
- int: a signed 64-bit decimal integer.
- uint: an unsigned 64-bit decimal integer.
- double: a finite, fully parsed floating-point value.
- enum: an exact match to one of the declared values.

The parser applies bounded input limits: 1 MiB per input, 16,384 entries,
4 KiB per line, 96 bytes per property pattern, 256 bytes per context, and
256 enum values per declaration by default.

## Authorization

GuestPropertyContextAuthorizationPolicy is constructed with an immutable
GuestPropertyContexts map and explicit access rules. Each access rule names
one resolved property context and may contain allowed kernel peer UID, GID, and
security-context values. A write is allowed when at least one configured
principal matches. A rule with all principal lists empty grants nothing.

The policy fails closed for an invalid peer identity, unmapped property,
missing access rule, or unmatched principal. A declared value-type violation
returns an InvalidArgument error; the dispatcher maps that to the protocol's
invalid-value response.

PosixGuestPropertyPeerCredentialProvider currently supplies PID, UID, and
GID through SO_PEERCRED; it does not populate security_context. Therefore
security-context allow-list entries cannot match until a trusted provider
obtains that label. UID/GID allow-lists apply to kernel-reported peer credentials and are explicit engine policy, not
Android SELinux domain authorization.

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
