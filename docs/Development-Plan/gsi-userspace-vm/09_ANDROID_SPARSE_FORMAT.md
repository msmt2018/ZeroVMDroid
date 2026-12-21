# Android Sparse Image Format

## Purpose
Specify parsing and bounded materialization of Android sparse images. Filesystem parsing operates on a validated logical raw byte stream.

## Structures
Validate the Android sparse magic 0xed26ff3a, major/minor version, file and chunk header sizes, block size, total block count, total chunk count and image checksum. Canonical chunk types:
- RAW (0xCAC1): payload contains expanded chunk bytes.
- FILL (0xCAC2): 4-byte pattern repeated over the expanded chunk.
- DONT_CARE (0xCAC3): logical output range represented as zeroes or a sparse hole.
- CRC32 (0xCAC4): checksum record; contributes no output blocks.

Read fields according to the format definition and declared header sizes; do not assume host structure packing.

## Invariants
Validate magic, supported major version and minimum header sizes. Require valid non-zero block size. Compute total output size with checked multiplication. Bound chunk count and require parsed count to match. Validate each total_sz against chunk header size and payload requirements. RAW payload bytes must equal chunk blocks multiplied by block size. FILL must carry its 4-byte pattern. DONT_CARE has no payload. CRC32 has its specified payload size and does not advance output position. Accumulated blocks must not exceed and must finally equal total_blocks. Validate optional image checksum. Reject unexpected trailing bytes unless a documented wrapper permits them.

## Reader
Expose readAt(offset,length) over a virtual raw image. RAW maps to source ranges; FILL synthesizes pattern bytes; DONT_CARE returns zeroes. Do not expand the entire image into memory. Materialization creates a separate derived artifact after storage budgeting and records source hash and transformation.

## Errors and tests
Errors: BAD_MAGIC, VERSION_UNSUPPORTED, HEADER_TOO_SMALL, INVALID_BLOCK_SIZE, CHUNK_HEADER_INVALID, CHUNK_SIZE_INVALID, RAW_LENGTH_MISMATCH, FILL_LENGTH_INVALID, OUTPUT_OVERFLOW, BLOCK_COUNT_MISMATCH, CHECKSUM_MISMATCH and TRUNCATED_INPUT. Test every chunk type, mixed streams, malformed sizes, overflow, missing payload, checksums, random read boundaries, sparse-in-ZIP and fuzzed input.

A .img suffix does not prove Android sparse format.
