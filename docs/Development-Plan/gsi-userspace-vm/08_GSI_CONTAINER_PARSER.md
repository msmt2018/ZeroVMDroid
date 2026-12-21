# GSI Container Parser

## Purpose and status
Define a safe, read-only parser boundary for official GSI distribution containers. This is a design contract, not an implementation claim.

## Supported candidates
ZIP archives, raw images, Android sparse images, and conditional payload or partition metadata containers only when present in an in-scope official artifact. Detect by signature and validated structures, not filename alone.

## Architecture
InputSource provides bounded random-access reads over a file descriptor or document-provider stream. ProbeRegistry identifies candidate formats. ContainerReader enumerates entries. EntryValidator checks names, offsets, sizes, methods and checksums. ImageClassifier identifies sparse/raw and filesystem structures. MetadataExtractor reads Android metadata through read-only filesystem interfaces. ImportManifestWriter emits provenance and validation results.

## ZIP validation
Reject absolute paths, drive prefixes, NUL, backslash traversal, dot-dot segments, normalized path collisions, encrypted entries unless explicitly supported, unsupported compression, symlinks and special files. Bound archive size, entry count, per-entry and aggregate expanded sizes, compression ratio and nesting. Validate local headers against central directory, detect overlapping/out-of-range data, and account actual decompressed bytes. Duplicate normalized names are errors.

## Arithmetic and resource contract
Use checked 64-bit arithmetic for every offset, count and length. Validate every read against source length. Never allocate directly from an untrusted size. Parsers require cancellation points and bounded work units. Do not buffer whole images by default.

## Errors
BAD_MAGIC, TRUNCATED_INPUT, INVALID_HEADER, INTEGER_OVERFLOW, OUT_OF_RANGE, UNSUPPORTED_METHOD, ENCRYPTED_ENTRY, PATH_ESCAPE, DUPLICATE_ENTRY, SIZE_LIMIT, CHECKSUM_MISMATCH, UNSUPPORTED_CONTAINER and IO_FAILURE. Include entry and byte offset where known.

## Tests
Cover truncated headers, overflow, malicious paths, normalized duplicates, overlapping entries, ZIP bombs, CRC mismatch, unknown methods, sparse-in-ZIP, raw images, fuzz input and cancellation.

## Output
Return a read-only container index and provenance record. Never silently repair, rewrite or discard unsupported content. See 16_GSI_IMPORT_PIPELINE.md.
