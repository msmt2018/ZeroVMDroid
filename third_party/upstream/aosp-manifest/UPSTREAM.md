# Upstream source snapshot: aosp-manifest

- Repository: https://android.googlesource.com/platform/manifest
- Imported commit: 4d72de2fe043005a7b716283d562c4211bd9f02c
- Description: AOSP repo manifest
- Import method: full Git clone with recursive submodule checkout and Git LFS materialization
- Storage: actual source files are materialized in this repository; Git metadata is not copied.
- Revision policy: manifest-pinned revision when specified; otherwise the upstream default branch resolved at import time.
- License policy: preserve upstream LICENSE/COPYING/NOTICE files verbatim; licensing is not inferred by this workflow.
- Refresh: run the Download and import upstream source trees workflow.
