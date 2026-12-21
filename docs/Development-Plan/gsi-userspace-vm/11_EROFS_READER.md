# Read-only EROFS Image Reader

## Purpose
Specify a read-only EROFS reader. Feature support must be qualified against real official samples.

## Discovery and metadata
Validate superblock location, magic, block size, metadata addresses, root nid, inode count, feature bits, UUID and checksum fields for the detected format revision. Reject unknown incompatible features. Implement bounded readers for compact and extended inode layouts, directory entries, name encoding, xattrs and inline data. Validate nid ranges, offsets, alignment and lengths.

## Data layouts and compression
Distinguish supported flat/plain, inline and compressed layouts. Compressed files require cluster-index parsing, logical-to-physical mapping, algorithm identification and bounded decompression. LZ4, LZMA, deflate, zstd or other algorithms must be individually declared only after implementation and tests. Validate head/tail/partial cluster semantics, cluster sizes, physical ranges, overlap and decompressed output length.

## Components
SuperblockReader, FeatureValidator, MetadataBlockReader, Nid/InodeReader, DirectoryReader, XattrReader, DataLayoutResolver, PlainDataReader, InlineDataReader, CompressedClusterIndexReader, DecompressorRegistry and ReadOnlyErofsFileSystem.

## Safety
Use checked arithmetic; reject malformed references, cycles, out-of-image ranges and decompression bombs. Never allocate unbounded output or mutate the image. Unsupported algorithms/layouts return explicit errors.

## Errors and tests
BAD_MAGIC, UNSUPPORTED_FEATURE, INVALID_SUPERBLOCK, INVALID_INODE, INVALID_DIRECTORY, INVALID_XATTR, INVALID_CLUSTER_INDEX, UNSUPPORTED_COMPRESSION, DECOMPRESSION_LIMIT, CHECKSUM_MISMATCH, OUT_OF_RANGE and TRUNCATED_INPUT. Test plain/inline files, each supported codec, partial clusters, xattrs, malformed indexes, boundaries and fuzzing. Differentially compare with trusted EROFS tooling.

Parsing a superblock alone is not EROFS support; qualify the full feature set needed by each pinned sample.
