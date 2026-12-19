# scripts

Helper scripts.

## utilities

Build-time profiling tools live in
[`utilities/compilation_times/`](utilities/compilation_times/). See
[`utilities/compilation_times/README.md`](utilities/compilation_times/README.md)
for usage.

## runtime_prep

Scripts that prepare inputs for a run or batch of runs, before the application
is launched.

### Volume manifests

[`runtime_prep/generate_volume_manifest.sh`](runtime_prep/generate_volume_manifest.sh)
writes a stable, version-sorted list of volume display names from the volume
library. Each line is a directory name under `media/volumes`, which is what a
controller's `selected_volume` accepts.

```bash
# Every usable volume -> <repo>/volumes.txt
scripts/runtime_prep/generate_volume_manifest.sh

# Demos only, written to stdout
scripts/runtime_prep/generate_volume_manifest.sh --pattern 'demo_*' -o -
```

Options:

- `--volumes-dir DIR` — volume library root (default: `<repo>/media/volumes`).
- `-p, --pattern GLOB` — filter directory names (default: `*`).
- `-o, --output FILE` — manifest path (default: `<repo>/volumes.txt`); `-`
  writes to stdout, keeping diagnostics on stderr.

Directories without a `.vdb`, `.nvdb`, or `.zst` file are skipped with a
warning, since the volume reader rejects them at startup. The script requires
bash and GNU `find`; it uses `sort -V` when available and otherwise falls back
to plain `sort`.

### Slurm arrays

See [`runtime_prep/README.md`](runtime_prep/README.md) for how to map manifest
lines to Slurm array indices, plus a minimal batch script.

## Image metrics and scene patches

`PatchImageMetrics_*.py` and `PatchScene_*.py` modify image-metric and scene
data files.
