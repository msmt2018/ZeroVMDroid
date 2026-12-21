# AOSP and Google GSI Release Matrix

## Purpose

Track official artifact availability and test evidence independently for every Android target. The version list is a product target, not evidence that an official ARM64 GSI artifact is currently published for every release.

## Matrix

| Android target | Track | Official ARM64 artifact | Artifact ID / build | SHA-256 | GMS/AOSP | Qualification |
|---|---|---|---|---|---|---|
| 8.0 | Legacy | Research required | TBD | TBD | TBD | Not tested |
| 8.1 | Legacy | Research required | TBD | TBD | TBD | Not tested |
| 9 | Treble GSI | Verify official source | TBD | TBD | TBD | Not tested |
| 10 | Treble GSI | Verify official source | TBD | TBD | TBD | Not tested |
| 11 | Treble GSI | Verify official source | TBD | TBD | TBD | Not tested |
| 12 | Treble GSI | Verify official source | TBD | TBD | TBD | Not tested |
| 12L | Treble GSI | Verify official source | TBD | TBD | TBD | Not tested |
| 13 | Treble GSI | Verify official source | TBD | TBD | TBD | Not tested |
| 14 | Treble GSI | Verify official source | TBD | TBD | TBD | Not tested |
| 15 | Treble GSI | Verify official source | TBD | TBD | TBD | Not tested |
| 16 | Treble GSI | Verify official source | TBD | TBD | TBD | Not tested |
| 17 | Treble GSI | Verify official source | TBD | TBD | TBD | Not tested |
| 18 | Treble GSI | Verify release channel and artifact | TBD | TBD | TBD | Not tested |

## Artifact record requirements

Each row must be backed by:
- Official source URL and retrieval date.
- Release channel: stable, beta, preview or CI.
- Build ID, fingerprint and security patch level where available.
- Target architecture and GSI variant.
- Artifact filename, size and SHA-256.
- Container and compression type.
- Image type, filesystem and partition layout.
- GMS inclusion status.
- Companion metadata and extraction steps.
- License/redistribution restrictions.
- Importer test report and runtime qualification report.

## Source policy

Prefer official Android GSI documentation and official AOSP/Google distribution channels. AOSP CI artifacts must be identified as CI artifacts rather than silently treated as stable public releases. Community mirrors may be used only as explicitly labelled research copies, never as the authority for official availability.

## Qualification states

- UNKNOWN: no artifact evidence.
- DISCOVERED: official listing located.
- PINNED: exact artifact and checksum recorded.
- IMPORTED: importer test passed.
- BOOT_TESTED: runtime boot test passed to a recorded stage.
- QUALIFIED: full acceptance suite passed.
- BLOCKED: documented technical or distribution blocker.

No version may be marked supported based solely on adjacent-version results.
