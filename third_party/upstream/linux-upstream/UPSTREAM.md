# Upstream source snapshot: linux-upstream

- Repository: https://github.com/torvalds/linux.git
- Imported commit: 09a36f3815fa2b8b490d085bd52abe1817fe9b25
- Description: Upstream Linux kernel
- Import method: full Git clone with recursive submodule checkout and Git LFS materialization
- Storage: actual source files are materialized in this repository; Git metadata is not copied.
- Revision policy: manifest-pinned revision when specified; otherwise the upstream default branch resolved at import time.
- License policy: preserve upstream LICENSE/COPYING/NOTICE files verbatim; licensing is not inferred by this workflow.
- Refresh: run the Download and import upstream source trees workflow.
