#!/usr/bin/env bash
#
# Write a stable, version-sorted manifest of volume display names.
#
# A controller's "selected_volume" is matched against the directory names under
# the volume library (VDBLibraryReader uses the entry directory name as the
# display name), so one line per usable directory is exactly what a Slurm job
# array needs:
#
#   VOL=$(sed -n "$((SLURM_ARRAY_TASK_ID + 1))p" volumes.txt)
#   jq --arg v "$VOL" '.selected_volume = $v' default_controller.json
#
# Directories with no volume data file are skipped: VDBLibraryEntryReader
# rejects them ("No volume data file found") when the simulation starts.
#
# Usage:
#   scripts/runtime_prep/generate_volume_manifest.sh [options]
#
# Options:
#   --volumes-dir DIR  Volume library root (default: <repo>/media/volumes)
#   -p, --pattern GLOB Only consider directory names matching GLOB
#                      (default: '*'; e.g. 'demo_*' to skip dragon/teapot)
#   -o, --output FILE  Manifest path (default: <repo>/volumes.txt).
#                      Use '-' to write the manifest to stdout.
#   -h, --help         Show this help.
#
# Output is one display name per line. Diagnostics go to stderr, so
# `-o -` keeps stdout clean.

set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd -- "$script_dir/../.." && pwd)

volumes_dir="$repo_root/media/volumes"
output="$repo_root/volumes.txt"
pattern='*'

usage() {
    cat <<'EOF'
Write a stable, version-sorted manifest of volume display names.

Usage:
  scripts/runtime_prep/generate_volume_manifest.sh [options]

Options:
  --volumes-dir DIR  Volume library root (default: <repo>/media/volumes)
  -p, --pattern GLOB Only consider directory names matching GLOB
                     (default: '*'; e.g. 'demo_*' to skip dragon/teapot)
  -o, --output FILE  Manifest path (default: <repo>/volumes.txt).
                     Use '-' to write the manifest to stdout.
  -h, --help         Show this help.

Output is one display name per line. Diagnostics go to stderr, so
`-o -` keeps stdout clean.
EOF
}

die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

while [ $# -gt 0 ]; do
    case "$1" in
    --volumes-dir)
        [ $# -ge 2 ] || die "--volumes-dir requires a directory"
        volumes_dir=$2
        shift 2
        ;;
    -p | --pattern)
        [ $# -ge 2 ] || die "--pattern requires a glob"
        pattern=$2
        shift 2
        ;;
    -o | --output)
        [ $# -ge 2 ] || die "--output requires a path or '-'"
        output=$2
        shift 2
        ;;
    -h | --help)
        usage
        exit 0
        ;;
    --)
        shift
        break
        ;;
    *)
        usage >&2
        die "unknown argument: $1"
        ;;
    esac
done

[ -d "$volumes_dir" ] || die "volume library directory not found: $volumes_dir"

# Volume data extensions accepted by VDBLibraryEntryReader (case-sensitive).
is_volume_data_dir() {
    local found
    found=$(find "$1" -mindepth 1 -maxdepth 1 -type f \
        \( -name '*.vdb' -o -name '*.nvdb' -o -name '*.zst' \) \
        -print -quit)
    [ -n "$found" ]
}

shopt -s nullglob

names=()
skipped=()
for entry in "$volumes_dir"/$pattern; do
    [ -d "$entry" ] || continue

    if is_volume_data_dir "$entry"; then
        names+=("$(basename -- "$entry")")
    else
        skipped+=("$(basename -- "$entry")")
    fi
done

if [ "${#names[@]}" -eq 0 ]; then
    die "no directories containing volume data under $volumes_dir (pattern: $pattern)"
fi

if sort -V </dev/null >/dev/null 2>&1; then
    sort_args=(-V)
else
    sort_args=()
fi

sorted=$(printf '%s\n' "${names[@]}" | LC_ALL=C sort "${sort_args[@]}")
count=$(printf '%s\n' "$sorted" | wc -l)

for name in "${skipped[@]}"; do
    printf 'warning: skipping %s (no .vdb, .nvdb, or .zst file)\n' "$name" >&2
done

if [ "$output" = "-" ]; then
    printf '%s\n' "$sorted"
else
    output_dir=$(dirname -- "$output")
    mkdir -p -- "$output_dir"

    tmp=$(mktemp "$output.XXXXXX")
    trap 'rm -f -- "$tmp"' EXIT
    printf '%s\n' "$sorted" >"$tmp"
    mv -- "$tmp" "$output"
    trap - EXIT

    printf 'wrote %d volume(s) to %s\n' "$count" "$output" >&2
fi
