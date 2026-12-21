# Source File Map

## Repository baseline

Repository: msmt2018/ZeroVMDroid, branch main. The audited root snapshot contains .github/workflows, docs, sources and third_party plus README. Recursive Git tree was truncated; this is not an exhaustive file inventory.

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

## Existing upstream source mirrors

- third_party/upstream/AEmulator-main/
- third_party/upstream/AEmulator-Plus-main/
- third_party/upstream/DroidVM-master/
- Additional upstream projects including Anbox and graphics/runtime components.

The visible snapshot reports thousands of entries under AEmulator-Plus and is truncated. Complete path manifest and per-file audit remain pending.

## Build files

The root snapshot did not show settings.gradle.kts, build.gradle.kts, gradle/libs.versions.toml or CMakeLists.txt. Embedded upstream projects contain their own Gradle/CMake files. This is not proof that no ZeroDroid build entry exists elsewhere in the tree.

## Target source groups

- gsi/artifact, sparse, ext4, erofs, partition, analyzer, profile and instance-storage: documents 08–17.
- graphics/graphics-api, graphics-display, graphics-session, graphics-frame, graphics-transport, graphics-buffer, graphics-sync, graphics-guest, graphics-host, graphics-compositor, graphics-capture and graphics-diagnostics: document 18.
- app/activity, app/instance, app/display, app/service, app/ui/vm_display and app/viewmodel: document 19.

These are logical target groups, not existing file paths or implemented modules. Concrete source paths must follow repository audit and upstream review.

## Inventory completion requirements

1. Obtain non-truncated recursive tree or enumerate subtree SHAs.
2. Classify every file as project-owned, upstream mirror, generated artifact, documentation, workflow or test fixture.
3. Record upstream URL, revision, license and local modifications.
4. Identify all Gradle settings/build files and CMake entry points.
5. Map existing runtime code to target modules and mark gaps.
6. Record file-by-file AEmulator review status and source evidence.
