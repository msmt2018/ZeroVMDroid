# Source File Map

## Repository baseline

Repository: msmt2018/ZeroVMDroid, branch main. The root Git tree at the audited revision is non-truncated and contains .github, README.md, docs, sources and third_party. The third_party subtree contains a large set of upstream source mirrors.

## Existing project documentation

- docs/architecture/zero-root-gsi-virtualization-overall-plan.md
- docs/architecture/non-root-runtime-backends.md
- docs/architecture/gsi-guest-boot-and-rom-adaptation-guide.md
- docs/architecture/guest-display-runtime-session-activity-plan.md
- docs/architecture/angle-graphics-backend-integration-plan.md
- docs/architecture/dual-engine-implementation-blueprint.md
- docs/development/MASTER_DEVELOPMENT_PLAN.md
- docs/development/SOURCE_CODE_MAP.md
- docs/development/UPSTREAM_SOURCE_ADDITIONS.md

These are materials to reconcile, not proof that planned modules are implemented.

## Upstream source mirrors

- third_party/upstream/AEmulator-main/
- third_party/upstream/AEmulator-Plus-main/
- third_party/upstream/DroidVM-master/
- third_party/upstream/RedMagicEMU-main/
- third_party/upstream/anbox-master/
- third_party/upstream/android-system-core/
- third_party/upstream/android-virtualization-framework/
- third_party/upstream/cuttlefish/
- third_party/upstream/gfxstream/
- third_party/upstream/mesa/
- third_party/upstream/virglrenderer/
- third_party/upstream/waydroid-main/
- additional imported kernel, Binder, storage, graphics and utility projects.

## Verified AEmulator tree inventory

The two AEmulator subtree recursive Git Tree API results were individually fetched by subtree SHA and both returned `truncated=false`.

| Snapshot | Imported revision | Blobs | Trees | Important top-level source groups |
|---|---|---:|---:|---|
| AEmulator-main | `3b97ed585e484395c455aca7338d7ddcbf955d9f` | 2,039 | 169 | app, native, tools, docs, rom, tests |
| AEmulator-Plus-main | `98576099b268ccd6fc6c4cce848b77b8e6c71da6` | 5,353 | 457 | app, native, tools, docs, rom, tests |

AEmulator-main notable file counts: 1,186 .so, 148 .rc, 97 .c, 60 .kt, 28 .java, 24 .h, 20 .s and 196 .xml. AEmulator-Plus-main contains 4,048 files under app/, 1,106 under native/, 93 under tools/, 48 under docs/, 19 under rom/ and 14 under tests/. These are snapshot inventory counts, not source ownership or implementation quality judgments.

## Embedded build roots

Both embedded snapshots contain:
- settings.gradle.kts
- build.gradle.kts
- app/build.gradle.kts
- gradle wrapper files
- Native build definitions, including Android.bp in the Plus native tree.

The outer ZeroVMDroid root and embedded upstream build roots are distinct. Do not infer outer project build absence from an incomplete earlier listing. Outer build entry-point audit remains separate.

## High-value native paths

AEmulator-main:
- native/guest64/<release>/run64.c
- native/guest64/<release>/bclient.c
- native/guest64/<release>/binderd.c
- native/guest64/<release>/bproto.h
- native/guestshim/aemushim.c
- native/guestshim/ashmem.c
- native/hostjni/dhdrun.c
- native/hostjni/hostjni.c
- native/glbridge/guest.c
- native/glbridge/host.c
- native/glbuf/glbuf.c
- native/glroute/route.c
- native/glsplit/split.c

AEmulator-Plus adds/extends:
- native/aemu_selinux/
- native/selinux64_state.h
- native/guest64/<release>/
- native/glbridge/
- native/archive/
- native/allocsvc/
- native HAL and device compatibility components.

Detailed evidence is in 05_AEMULATOR_SOURCE_RESEARCH.md.

## Target ZeroDroid source groups

- gsi/artifact, sparse, ext4, erofs, partition, analyzer, profile and instance-storage: documents 08–17.
- graphics/graphics-api, graphics-display, graphics-session, graphics-frame, graphics-transport, graphics-buffer, graphics-sync, graphics-guest, graphics-host, graphics-compositor, graphics-capture and graphics-diagnostics: document 18.
- app/activity, app/instance, app/display, app/service, app/ui/vm_display and app/viewmodel: document 19.

These are logical target groups, not existing file paths or implemented modules.

## Remaining inventory tasks

1. Audit the outer ZeroVMDroid sources/ and docs/ trees and locate any outer build root.
2. Record complete native source path manifests for each AEmulator snapshot in bounded batches.
3. Review all native files by subsystem, de-duplicate identical versioned sources by blob SHA, and record actual diffs.
4. Classify bundled .so/JAR/ROM assets separately from source code.
5. Record per-file license provenance and local modifications.
6. Reconcile upstream capabilities with ZeroDroid requirements; do not copy wholesale.
