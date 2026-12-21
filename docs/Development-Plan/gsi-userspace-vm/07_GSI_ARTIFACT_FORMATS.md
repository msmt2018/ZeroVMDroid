# GSI Artifact Formats

## Scope

This document defines the supported artifact boundary and the inspection pipeline. It does not claim that every listed format occurs in every official release.

## Input classes

1. Raw system image.
2. Android sparse system image.
3. Official GSI ZIP containing one or more supported image artifacts.
4. Officially associated metadata files.
5. Conditional OTA payload container, only where present in an in-scope official GSI distribution.
6. Conditional super/logical partition metadata for analysis when an official supported artifact contains it.
7. Conditional boot/init_boot images for metadata and compatibility analysis, not a commitment to boot arbitrary factory packages.

## Detection pipeline

1. Open the selected artifact through a scoped file descriptor or document-provider grant.
2. Enforce input size, entry-count, path and decompression limits.
3. Detect container by signature and structural validation, not filename alone.
4. For ZIP, reject path traversal, duplicate ambiguous paths and unsupported compression methods.
5. Identify candidate GSI image entries and associated metadata.
6. Verify checksums/signatures when the official artifact provides them.
7. Detect Android sparse magic and validate chunk headers, lengths and output bounds.
8. Identify raw filesystem image and inspect ext4/EROFS metadata.
9. Parse build properties, ABI, VINTF, APEX and init metadata from a read-only view.
10. Emit an immutable import report with provenance and all unsupported features.

## Required parser safety

- Checked integer arithmetic for every offset, count and length.
- No unchecked allocation from untrusted size fields.
- Bounded decompression and archive expansion.
- No extraction outside the designated import staging directory.
- No symlink or hardlink escape.
- Explicit handling of truncated, malformed and unsupported structures.
- Preserve the original image; transformations produce a separate derived artifact with provenance.
- Report unsupported encryption, compression, filesystem features or partition layouts rather than silently skipping them.

## Format-specific follow-up

- Android sparse: [09_ANDROID_SPARSE_FORMAT.md](09_ANDROID_SPARSE_FORMAT.md)
- ext4: [10_EXT4_READER.md](10_EXT4_READER.md)
- EROFS: [11_EROFS_READER.md](11_EROFS_READER.md)
- Dynamic partitions: [12_DYNAMIC_PARTITION_PARSER.md](12_DYNAMIC_PARTITION_PARSER.md)
- Import pipeline: [16_GSI_IMPORT_PIPELINE.md](16_GSI_IMPORT_PIPELINE.md)

## Output contract

The importer produces a manifest containing source identity, hashes, detected container, image entries, filesystem metadata, partition metadata, GSI profile, validation warnings, unsupported features and a deterministic import result. It must not mutate the source artifact.
