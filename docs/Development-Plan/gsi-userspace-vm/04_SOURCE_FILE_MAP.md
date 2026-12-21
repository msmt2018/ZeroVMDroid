# Source File Map

## Repository baseline

Repository: `msmt2018/ZeroVMDroid`, branch `main`. The current root tree contains `.github/workflows`, `docs`, `sources` and `third_party`, plus README. The recursive Git tree response is marked truncated, so this is a verified top-level snapshot rather than a complete exhaustive file inventory.

## Existing project documentation

- `docs/architecture/zero-root-gsi-virtualization-overall-plan.md`
- `docs/architecture/non-root-runtime-backends.md`
- `docs/architecture/gsi-guest-boot-and-rom-adaptation-guide.md`
- `docs/architecture/guest-display-runtime-session-activity-plan.md`
- `docs/architecture/angle-graphics-backend-integration-plan.md`
- `docs/architecture/dual-engine-implementation-blueprint.md`
- `docs/development/MASTER_DEVELOPMENT_PLAN.md`
- `docs/development/SOURCE_CODE_MAP.md`
- `docs/development/UPSTREAM_SOURCE_ADDITIONS.md`

These are existing materials to reconcile, not proof that the planned product modules are implemented.

## Existing upstream source mirrors

The repository tree includes:
- `third_party/upstream/AEmulator-main/`
- `third_party/upstream/AEmulator-Plus-main/`
- `third_party/upstream/DroidVM-master/`
- Additional upstream projects including Anbox and graphics/runtime components.

The visible tree snapshot reports thousands of entries under AEmulator-Plus and is truncated. A complete path manifest must be generated from a local checkout or paginated Git tree traversal before claiming a complete source inventory.

## Build files

The root-level tree snapshot did not show `settings.gradle.kts`, `build.gradle.kts`, `gradle/libs.versions.toml` or `CMakeLists.txt`. Embedded upstream projects do contain their own Gradle/CMake files. This must not be mistaken for a ZeroDroid root build configuration.

## Target source map

The target module and package map is specified in [03_MODULE_DEPENDENCY_GRAPH.md](03_MODULE_DEPENDENCY_GRAPH.md). Concrete source paths must be assigned only after the repository audit determines whether existing implementation files can be retained, moved or replaced.

## Inventory completion requirements

1. Obtain a non-truncated recursive tree or enumerate subtree SHAs.
2. Classify every file as project-owned, upstream mirror, generated artifact, documentation, workflow or test fixture.
3. Record upstream repository, revision, license and local modifications.
4. Identify all existing Gradle settings/build files and CMake entry points.
5. Map existing runtime code to target modules and mark gaps.
