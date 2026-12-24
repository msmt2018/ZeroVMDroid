# Guest Bionic Property Area Image and Mapping

## Scope

`GuestPropertyAreaImageBuilder` serializes one immutable
`GuestPropertySnapshot` into the current Bionic property-area trie layout.
`GuestPropertyAreaMapping` stores that image in a Linux memfd, removes the
writable mapping, applies kernel write/size seals, and exposes a descriptor
that can be mapped with `PROT_READ | MAP_SHARED`.

This is a snapshot export, not a live property-area implementation. Updating
`GuestPropertyArea` or sending a property-service write does not mutate an
already-created mapping. A new snapshot and mapping must be created to publish
a new image. Do not advertise this component as a complete stock-Bionic
property service.

## Layout contract

The builder emits the current property-area magic/version and the 128-byte
area header. The default area size is 128 KiB, matching the normal Bionic
`PA_SIZE`; callers targeting a Bionic build configured with
`LARGE_SYSTEM_PROPERTY_NODE` must explicitly select its 1 MiB area size.
The root trie node is followed by the 92-byte dirty-backup area reserved by
current Bionic. Trie nodes use 32-bit relative offsets, a 20-byte fixed
prefix, and NUL-terminated segments. Property records use the 96-byte fixed
prefix (serial plus 92-byte value storage) followed by the NUL-terminated
property name.

Sibling nodes are emitted as balanced binary search trees using Bionic's
segment ordering (length first, then bytewise lexical order). Every offset,
record, name, value, and total image size is bounded before allocation.
The existing `GuestPropertyAreaImage::parse` parser is used in round-trip
tests to ensure the serialized graph can be read back.

## Mapping and descriptor ownership

The mapping owner holds the memfd until reset/destruction. The memfd is sealed
with `F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL`. The writable
mapping is removed before write sealing. A Guest can map the descriptor
read-only; a shared writable mapping is rejected by the kernel.

The descriptor is a Host descriptor. The VM owner must install/pass it through
the Guest FD or Guest VFS mechanism and keep the mapping alive while Guest
processes may access it. This class does not add a path under Host
`/dev/__properties__`, does not expose the Host property service, and does
not implement descriptor transfer or Guest mmap syscall handling.

## Compatibility boundary

The binary layout is based on AOSP Bionic's current
`libc/system_properties/prop_area.cpp` and
`libc/system_properties/include/system_properties/prop_area.h` contracts.
Stock Bionic read-only area discovery also performs file metadata checks
(including root ownership and write-permission checks) in its normal
filesystem path. An app-owned memfd alone does not satisfy those checks.
End-to-end stock-Bionic integration therefore still requires a Guest-side
FD/workspace handoff or Guest VFS metadata behavior compatible with the
selected Bionic revision. Neither is claimed by this component.

The memfd snapshot is immutable. Bionic's live property-change notification,
global serial area, multi-context property-area discovery, and dynamic trie
publication are not implemented here. Property writes continue to use the
separate VM-scoped Unix-domain property-service protocol.
