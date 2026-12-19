# runtime_prep

Scripts that prepare inputs for a run or batch of runs before the application
is launched.

## The volume manifest

[`generate_volume_manifest.sh`](generate_volume_manifest.sh) writes a stable
list of every volume the application can load, one per line:

```bash
scripts/runtime_prep/generate_volume_manifest.sh               # -> <repo>/volumes.txt
scripts/runtime_prep/generate_volume_manifest.sh -p 'demo_*'   # demos only
scripts/runtime_prep/generate_volume_manifest.sh -o -          # stdout
```

Each line is a directory name under `media/volumes`. That is exactly what a
controller's `selected_volume` expects: the volume reader uses the directory
name as the display name. Directories without a `.vdb`, `.nvdb`, or `.zst` file
are skipped, because the app fails at startup if asked for one. Entries are
version-sorted, so `demo_2` comes before `demo_10`.

## Driving a Slurm array

A job array runs one script once per index, exposing the 0-based index as
`SLURM_ARRAY_TASK_ID`. The manifest is the index-to-volume mapping: task `N`
reads line `N + 1`.

Size the array from the manifest and submit:

```bash
scripts/runtime_prep/generate_volume_manifest.sh
N=$(wc -l < volumes.txt)

mkdir -p logs   # Slurm will not create the --output directory for you
sbatch --array=0-$((N-1))%4 \
  --export=ALL,VOLUMES_FILE="$PWD/volumes.txt" \
  volumes.sbatch
```

Submit from the repo root (or pass `REPO=...`); `%4` caps how many tasks run
concurrently.

A minimal batch script (`volumes.sbatch`):

```bash
#!/usr/bin/env bash
#SBATCH --job-name=vol-rotate
#SBATCH --ntasks=1
#SBATCH --gres=gpu:1
#SBATCH --output=logs/vol-%A_%a.out

set -euo pipefail

REPO=${REPO:-$SLURM_SUBMIT_DIR}
APP=${APP:-$REPO/build/Release/compute_volumetrics}
VOLUMES_FILE=${VOLUMES_FILE:-$REPO/volumes.txt}

VOL=$(sed -n "$((SLURM_ARRAY_TASK_ID + 1))p" "$VOLUMES_FILE")
[ -n "$VOL" ] || { echo "no volume at index $SLURM_ARRAY_TASK_ID"; exit 0; }

WORK="$REPO/out/rotate-${SLURM_ARRAY_JOB_ID}/$VOL"
mkdir -p "$WORK"

# Same settings as the canonical controller; only the volume changes.
jq --arg v "$VOL" '.selected_volume = $v' \
  "$REPO/media/controllers/default_controller.json" > "$WORK/controller.json"

# The app creates its timestamp_pid capture directory relative to the CWD.
cd "$WORK"
exec "$APP" --appConfig "$REPO/media/appConfig.json" \
            --controller "$WORK/controller.json" \
            --forceRenderingDeviceIndex 0
```

Why index by position rather than by name? The manifest lists only directories
that can actually load, so `0..N-1` has no gaps, and the array does not need to
know the naming scheme. The tradeoff is stability: regenerate the manifest only
between submissions. Changing it renumbers the tasks, so a retry
(`--array=3,17,42`) must use the manifest the original submission used.

Each run's JSON records `fog_volume_name`, so an output directory can still be
matched back to its volume if results are moved or renamed later.

## AI Use Disclosure

This README was written by AI: Claude Code running the `deepseek-v4.1-flash:cloud`
model (version 4.1, Flash, cloud deployment). A human maintainer reviewed it.
