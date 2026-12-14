# Compilation time measurements

Snapshots produced by `scripts/utilities/compilation_times/profile_build_times.py`
(one JSON per run plus a `LATEST` pointer). Snapshots live in
`artifacts/<preset>/` and record the git SHAs they were taken at.

## Run: clean baseline — 2026-12-13

- **Preset / build tree:** `linux-clang-debug-ninja` (Debug, Ninja)
- **Compiler:** Ubuntu clang 21.1.8
- **Jobs:** 12 (all logical cores), `-j 12`
- **Git:** `492b9d218d56` (branch `150-clean-compile-times`)
- **Snapshot:** `linux-clang-debug-ninja/2026-12-13T232252Z-clean-baseline.json`

### Machine

- CPU: Intel Core i7-6800K @ 3.40 GHz (6 cores / 12 threads, boost 4.1 GHz)
- Memory: 31 GiB
- OS: Linux 7.0.0-44-generic (kernel), CMake 4.2.3, Python 3.14

### Results (clean build)

| Metric | Value |
| --- | --- |
| Wall time | 423.0 s (~7.1 min) |
| Σ compile (sum of unit times) | 4887.5 s |
| Effective parallelism | 11.6x |
| Compile edges (incl. 5 PCH) | 892 |
| Σ link/custom | 62.5 s |

Notes: the wall time is what a user waits; Σ compile is ~11.6x larger because the
build is parallel. Slowest single unit was `src/VolumeDataBase.cpp` (61.5 s).
PCH generation (`.gch`) accounts for 5 units of ~15 s each.

**Per-project Σ compile:**

| Project | Time | Share |
| --- | ---: | ---: |
| starlight | 3105.5 s | 62.7% |
| compute_volumetrics | 992.8 s | 20.1% |
| Starlight-Terrain | 313.3 s | 6.3% |
| Starlight-Skybox | 250.7 s | 5.1% |
| Starlight-Windowing | 186.7 s | 3.8% |
| unit_tests | 101.0 s | 2.0% |

**Top 10 translation units**

| Time | File |
| ---: | --- |
| 61.5 s | src/VolumeDataBase.cpp |
| 34.1 s | src/Volume.cpp |
| 29.8 s | src/InteractiveMode.cpp |
| 28.6 s | src/InteractiveApplication.cpp |
| 28.2 s | src/Application.cpp |
| 27.8 s | src/FogData.cpp |
| 27.6 s | src/service/detail/image_metric_manager/FileWriteFunction.cpp |
| 26.6 s | src/service/ImageMetricManager.cpp |
| 26.1 s | src/service/detail/image_metric_manager/ImageMetrics_json.cpp |
| 25.8 s | src/service/SimulationController.cpp |

### Reproducing

```
python3 scripts/utilities/compilation_times/profile_build_times.py \
    record --preset linux-clang-debug-ninja --clean [--label NAME]
```

The build tree must be configured first (`cmake --preset linux-clang-debug-ninja`)
with CMake ≥ 4.0 (the `Starlight-Windowing` submodule requires it). To compare two
runs: `... compare --preset <preset> --baseline <snapshot.json>`.
