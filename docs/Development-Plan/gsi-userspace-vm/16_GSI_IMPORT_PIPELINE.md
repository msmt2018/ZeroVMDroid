# GSI Import Pipeline

## Goal
Define a deterministic, cancellable and auditable pipeline from selected official artifact to immutable imported Guest system record.

## Stages
1. Acquire a scoped URI/file descriptor and record source name, size and origin.
2. Stream SHA-256 and detect signatures without trusting filename.
3. Index ZIP/raw/conditional payload containers under limits.
4. Validate Android sparse/raw image structure and checksums.
5. Parse GPT/LP metadata only when present and applicable.
6. Probe ext4/EROFS and validate supported feature sets.
7. Analyze properties, ELF/ABI, VINTF, APEX and init metadata.
8. Evaluate compatibility against implemented Guest runtime and virtual HAL capabilities.
9. Stage immutable source/derived artifacts in managed storage.
10. Atomically commit manifest and stable GsiImageId after mandatory validation.
11. Publish diagnostics, warnings, unsupported features and evidence.

## State machine
QUEUED → ACQUIRING → HASHING → INDEXING → VALIDATING_IMAGE → ANALYZING → COMPATIBILITY_CHECK → STAGING → COMMITTING → IMPORTED. Terminal states: FAILED, CANCELLED, UNSUPPORTED and NEEDS_USER_ACTION. Persist monotonic transitions; retries create new attempt records.

## Contracts
GsiImageId is stable imported-artifact identity. ImportRequest contains source URI, display name, optional expected hash and policy. ImportProgress contains stage, byte progress and cancellability. ImportReport contains source hash, parser versions, image facts, profile, compatibility findings, warnings and errors. ImportedGsi references managed storage and report. ImportError contains stable code, stage, source offset/path, retryability and detail.

## Atomicity and storage
Never mutate source. Stage on same filesystem as final storage, flush data/metadata as required, then atomically promote. Persist database state only after promotion; reconcile orphaned staging/final files after crashes. Enforce quota and free-space headroom. Stream large images; never load a full GSI into heap. Cancellation closes resources and leaves no partially committed ImportedGsi.

## Provenance
Record SHA-256, optional official checksum/signature evidence, source, import time, parser/analyzer versions, transformations and derived hashes. A hash proves identity, not official origin.

## Report and acceptance
Report container, entries, sparse/raw status, logical size, filesystem/features, partition map, fingerprint, SDK/release, ABI, VINTF, APEX, init, blockers, warnings, parser limitations and final state. Test cancellation at every stage, low storage, revoked URI permission, malformed inputs, duplicate imports, crash recovery and deterministic reports.
