# Source File Map

> Repository: msmt2018/ZeroVMDroid, branch main. Updated 2026-12-21.
> Distinguish existing repository content, upstream mirrors and proposed implementation files.

## Current top-level tree

Verified entries: .github/, README.md, docs/, sources/ and third_party/. The root listing does not establish a production Android application build. Outer build entry-point and complete source inventory remain to be audited.

## Existing design documents

The authoritative userspace series is 00–04, 05_AEMULATOR_SOURCE_RESEARCH.md, 06_AOSP_GSI_RELEASE_MATRIX.md, 07_GSI_ARTIFACT_FORMATS.md, 08_GSI_CONTAINER_PARSER.md, 09_ANDROID_SPARSE_FORMAT.md, 10_EXT4_READER.md, 11_EROFS_READER.md, 12_DYNAMIC_PARTITION_PARSER.md, 13_GSI_METADATA_ANALYZER.md, 14_ANDROID_INIT_LANGUAGE.md, 15_VINTF_COMPATIBILITY.md, 16_GSI_IMPORT_PIPELINE.md, 17_GSI_INSTANCE_STORAGE.md, 18_GUEST_GRAPHICS_DISPLAY_PIPELINE.md and 19_MULTI_INSTANCE_ACTIVITY_LIFECYCLE.md.

New integrated references:
- 20_MASTER_DESIGN_AND_IMPLEMENTATION_PLAN.md
- 21_SOURCE_FILE_MAP_DETAILED.md

Focused source audit reports include:
- 09_NATIVE_ARM64_SECCOMP_SIGSYS_AUDIT.md
- 10_GUEST_SYSCALL_COMPATIBILITY_AUDIT.md
- 11_GUEST_PROCESS_THREAD_RUNTIME_AUDIT.md
- 12_GUEST_EXEC_ELF_LIFECYCLE_AUDIT.md
- 13_GUEST_ENTRY_ASSEMBLY_ABI_AUDIT.md
- 14_GUEST_FD_LIFECYCLE_AND_CLOSE_RANGE_AUDIT.md

Numeric prefixes collide between older feature specifications and later audit reports. Always use complete filenames.

## Upstream mirror inventory

Immediate directories under third_party/upstream include AEmulator-main, AEmulator-Plus-main, DroidVM-master, RedMagicEMU-main, adb, anbox-master, anbox-modules-master, waydroid-main, iDroid-main, android-common-kernel, android-system-core, android-system-extras, android-update-engine, android-virtualization-framework, aosp-manifest, avb, libvintf, sepolicy, crosvm, cuttlefish, goldfish-device, goldfish-kernel, Gunyah projects, kernel-binder, kernel-configs, kernel-manifest, kernel-virtio-msg, kernel-virtual-device, linux-upstream, gfxstream, mesa, virglrenderer, swiftshader, libdrm, libdmabufheap, Vulkan headers/loader, mkbootimg, payload-dumper-go, e2fsprogs, erofs-utils, f2fs-tools and supporting libraries.

This is an inventory, not a completed source audit or a declaration that all mirrors are production dependencies. Preserve upstream license and revision metadata.

## AEmulator snapshot inventory

| Snapshot | Imported revision | Tree SHA | Blobs | Trees |
|---|---|---|---:|---:|
| AEmulator-main | 3b97ed585e484395c455aca7338d7ddcbf955d9f | 3e982701d71215414377ca6c1152e75853895151 | 2,039 | 169 |
| AEmulator-Plus-main | 98576099b268ccd6fc6c4cce848b77b8e6c71da6 | 1cc4f7d3b49677b4db4dbe0c5424e264656111b3 | 5,353 | 457 |

Both recursive Git tree results were non-truncated. Deduplicated analysis identified 1,797 unique blob contents across the snapshots. This count includes non-source files and is not an audited-file count.

## Existing focused audit status

P09–P14 source-level reviews cover selected AEmulator runner, seccomp/SIGSYS, syscall, process/thread, ELF/entry and FD paths. They are not build or real-device tests. Full audit of the 1,797 unique blobs is not complete.

## Target implementation map

See 21_SOURCE_FILE_MAP_DETAILED.md for proposed source paths, responsibilities, dependencies, upstream anchors and mandatory audit metadata. Planned paths are not existing files unless explicitly marked.

## Outstanding inventory

1. Enumerate complete outer sources/, docs/ and .github/ trees and locate actual build root.
2. Generate machine-readable path manifests for all upstream mirrors.
3. Classify source, generated code, binary assets, ROM artifacts, tests and docs.
4. Deduplicate identical source blobs by SHA and record version-specific changes.
5. Review license provenance before reuse.
6. Complete subsystem-by-subsystem source audit and map findings to target files.
7. Track source audit, build validation and device qualification independently.
