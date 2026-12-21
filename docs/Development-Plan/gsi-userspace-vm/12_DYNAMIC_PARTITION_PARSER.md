# GPT and Dynamic Partition Metadata Parser

## Purpose
Define parsing for partition metadata that may accompany supported official GSI artifacts. This does not include arbitrary OEM factory firmware.

## GPT
Validate protective MBR when present, primary and backup GPT headers, header size and CRC, partition-entry array CRC, usable LBA range, entry count/size, GUIDs and partition bounds. Report primary/backup disagreement; never silently rewrite metadata. Use checked LBA-to-byte arithmetic and reject out-of-range or overlapping partitions unless a documented rule permits overlap.

## Logical partition metadata
Parse Android LP metadata using definitions for the detected metadata version. Validate geometry, metadata maximum size, slot layout, checksums, header/table sizes, partition/group/block-device indices, extent counts and extent ranges. Model block devices, groups, logical partitions, attributes, linear extents and metadata slots.

Validate extent references and require the sum of logical extent lengths to match declared partition size. Resolve reads through a bounded virtual block device; do not materialize a full super image by default.

## Snapshot handling
Record slot and snapshot/merge indicators where present. Do not interpret dynamic snapshot/COW metadata as ordinary linear extents. Unsupported snapshot layouts return UNSUPPORTED_LAYOUT.

## Output and tests
Emit a partition map with source offsets, logical sizes, alignment, slot, group, attributes, filesystem probe and validation status. Test GPT CRCs, primary/backup disagreement, malformed entries, overlaps, LP versions, redundant metadata, extent boundaries, multi-device mapping and unsupported snapshot states.

If an official artifact is a standalone system image, LP parsing is not mandatory on its critical path.
