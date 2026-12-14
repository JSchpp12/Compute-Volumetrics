# compilation_times

Tools for measuring and comparing compile times.

## profile_build_times.py

Measures and compares compile times of the Ninja builds for this repo
(the app plus all `extern/*` submodules).  It runs the build, parses
Ninja's `.ninja_log`, ranks each translation unit, and saves a snapshot
under `out/build-times/<preset>/` (gitignored) with the git SHAs it was
recorded at — so compile-time work on a branch can be diffed against a
baseline.

Build tree must already be configured: `cmake --preset <preset>`.

```sh
# Full clean build + snapshot (the real measurement):
python3 scripts/utilities/compilation_times/profile_build_times.py record --preset linux-clang-debug-ninja --clean --label baseline

# Re-print a snapshot:
python3 scripts/utilities/compilation_times/profile_build_times.py report --from out/build-times/linux-clang-debug-ninja/<snapshot>.json

# Compare the latest run against a baseline (deltas ≥ 0.1 s):
python3 scripts/utilities/compilation_times/profile_build_times.py compare --preset linux-clang-debug-ninja --baseline <snapshot>.json
```

Notes:

- `record` truncates `.ninja_log` before each build so the log contains only
  that run's edges.
- `compare` refuses to compare snapshots with differing `nproc`, compiler or
  build type (`--force` to override).
- Snapshots are machine-local artifacts; do not commit them.
