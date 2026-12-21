# Read-only ext4 Image Reader

## Purpose
Define the minimum safe ext4 reader for official GSI inspection. Initial scope is read-only metadata and file access; journal replay and writes are excluded.

## Superblock and features
Validate superblock location and magic, block size, inode size, block/group geometry, descriptor size, filesystem length and feature flags. Maintain an explicit feature matrix for 64-bit block numbers, extents, metadata checksums, flex_bg, meta_bg, bigalloc, inline data, casefold, encryption, verity, journal and directory formats. Reject unsupported incompatible features.

## Components
SuperblockReader and FeatureSetValidator; GroupDescriptorReader; InodeReader; ExtentTreeReader; optional IndirectBlockReader only if required; DirectoryReader; FileRangeReader; SymlinkResolver; bounded MetadataCache.

## Extent invariants
Validate extent header magic, entry/max counts, depth, logical ordering, physical block ranges, child references and checksums where required. Use checked block-to-byte conversions. Unwritten extents and holes read as zeroes. No physical read may escape image bounds.

## Safety and semantics
Never replay journal or mutate source. Symlink resolution remains inside image namespace and is bounded against loops/depth abuse. Reject malformed directory records, ambiguous duplicate names and unsupported encrypted content rather than returning fabricated plaintext. Enforce path and file-size limits.

## API
Expose stat, listDirectory and readFileRange. Distinguish NOT_FOUND, UNSUPPORTED_FEATURE, CORRUPT_FILESYSTEM, OUT_OF_RANGE and IO_FAILURE. Report feature flags and limitations to the analyzer.

## Tests and qualification
Use generated fixtures and pinned official samples. Test corrupt superblock, descriptor checksums, extent cycles/depth, sparse/unwritten extents, large files, directory corruption, symlink loops, overflow and fuzzed metadata. Differentially compare file hashes against trusted tooling. Do not claim general ext4 support until features observed in target GSI samples are covered.
