# GSI Instance Storage

## Purpose
Define immutable imported system images and per-VM writable state. Multiple Guest instances may share a verified read-only base only when safe lifetime and isolation are guaranteed.

## Layers
Imported base (immutable image and provenance); per-instance system overlay; per-instance userdata; per-instance metadata (properties, snapshots, boot state and profile); and bounded temporary runtime state.

Every storage object is owned by stable VmInstanceId and references GsiImageId.

## Isolation
VM A and VM B never share writable overlay, userdata, encryption material, property area, Binder state or runtime scratch paths. Read-only base sharing requires reference counting, integrity checks and safe deletion. Guest paths are mediated and cannot resolve to arbitrary host paths. Prevent traversal and cross-instance descriptor reuse.

## Copy-on-write design
Evaluate file-level overlay, block-level COW and filesystem-native mechanisms against the chosen filesystem and access pattern. Define base identity/hash, logical block/cluster size, mapping metadata/version, allocation accounting, crash consistency, discard/zero semantics, snapshot/rollback and corruption recovery. Do not assume OverlayFS works with every ext4/EROFS image or is available in the app sandbox. COW requires implementation proof.

## Lifecycle
Create isolated metadata/userdata and bind a compatible base. Pause/checkpoint is distinct from Activity stop. Closing releases runtime resources; storage retention follows policy. Deletion must not remove a base referenced by another instance. Activity destruction only detaches display resources.

## Capacity and data model
Estimate storage before import/create. Enforce per-instance/global quotas and free-space thresholds; report logical and physical usage separately. VmInstanceStorage records instance ID, image ID, base hash, overlay/userdata descriptors, metadata version, timestamps, mount/checkpoint and integrity state. Protect secrets with platform-backed storage and never log them.

## Tests
Test concurrent writes, base immutability, overlay isolation, crash recovery, truncated COW metadata, disk-full, deletion/reference races, rollback and cross-instance path/FD isolation. Deleting VM A must not change VM B's visible filesystem.
