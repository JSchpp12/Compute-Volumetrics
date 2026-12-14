#!/usr/bin/env python3
"""profile_build_times.py — measure and compare compile times for this repo's builds.

Runs the existing CMake preset builds, parses Ninja's ``.ninja_log`` (each edge's
start/end time in milliseconds) and attributes every compile/link step to its
project (the app, a Starlight submodule, unit tests).  Snapshots are written to
``out/build-times/<preset>/`` (gitignored) with the git SHAs they were taken at,
so the effect of compile-time work on a branch can be compared against a baseline.
Snapshots are exported next to this script in ``artifacts/<preset>/``.

Usage:
    python3 scripts/utilities/compilation_times/profile_build_times.py record --preset linux-clang-debug-ninja [--clean] [--label NAME]
    python3 scripts/utilities/compilation_times/profile_build_times.py compare --preset linux-clang-debug-ninja --baseline baseline.json
    python3 scripts/utilities/compilation_times/profile_build_times.py report --from out/build-times/x/2026-12-12T...json

Requires only the Python standard library.  The build tree must already be
configured (``cmake --preset <preset>``).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
SCRIPT_DIR = Path(__file__).resolve().parent
DEFAULT_OUT = SCRIPT_DIR / "artifacts"

# Most-specific path prefix (relative to the build dir) → project name.
# Checked in this order, first match wins.
PROJECT_PREFIXES = [
    ("extern/starlight/", "starlight"),
    ("extern/Starlight-Common/", "Starlight-Common"),
    ("extern/Starlight-Terrain/", "Starlight-Terrain"),
    ("extern/Starlight-Skybox/", "Starlight-Skybox"),
    ("extern/Starlight-Windowing/", "Starlight-Windowing"),
    ("tests/", "unit_tests"),
    ("pch/", "PCH (shared)"),
    ("CMakeFiles/", "compute_volumetrics"),
    ("src/", "compute_volumetrics"),
]
FALLBACK_PROJECT = "(other)"

COMPILE_SUFFIXES = (".o", ".obj", ".gch", ".pch")
NOISE_THRESHOLD_S = 0.10  # compare: ignore deltas smaller than this


# ---------------------------------------------------------------------------
# .ninja_log parsing
# ---------------------------------------------------------------------------

def parse_ninja_log(build_dir: Path) -> list[dict]:
    """Parse .ninja_log into [{output, start_s, end_s, dur_s}].

    Log format (v7): ``# ninja log v7`` header, then per edge
    ``start end mtime output restat-hash`` with integer timestamp in
    milliseconds (verified empirically: a 1.5 s edge logged as 1519).
    """
    log = build_dir / ".ninja_log"
    edges: dict[tuple[str, int, int], int] = {}
    for line in log.read_text(errors="replace").splitlines():
        if line.startswith("#") or not line.strip():
            continue
        f = line.split("\t")
        if len(f) == 1:
            f = line.split(" ")
        if len(f) < 3:
            continue
        try:
            start, end = int(f[0]), int(f[1])
        except ValueError:
            continue
        # Fields are tab-separated (verified: this repo's Ninja writes
        # ``start\tend\tmtime\toutput\t[restat-hash]``); a path never contains
        # a tab, so the output is field 3 whatever the hash length is.
        output = f[3]
        if not output:
            continue
        output = normalize_path(output, build_dir)
        if output is None:
            continue
        edges.setdefault((output, start, end), True)
    return [
        {"output": o, "start_s": s / 1000.0, "end_s": e / 1000.0, "dur_s": (e - s) / 1000.0}
        for (o, s, e) in sorted(edges, key=lambda k: k[2])
    ]


def normalize_path(output: str, build_dir: Path) -> str | None:
    """Relativize a logged output against the build dir; drop paths outside it."""
    p = Path(output)
    if p.is_absolute():
        try:
            p = p.resolve().relative_to(build_dir.resolve())
        except ValueError:
            return None  # output outside the build dir (e.g. installed file)
    return p.as_posix()


def classify(edge: dict) -> None:
    """Fill in project, target and kind for an edge."""
    out = edge["output"]
    target = None
    m = re.search(r"CMakeFiles/([^/]+?)\.dir/", out)
    if m:
        target = m.group(1)
    for prefix, project in PROJECT_PREFIXES:
        if out.startswith(prefix):
            edge["project"] = project
            break
    else:
        edge["project"] = "compute_volumetrics" if "/" not in out else FALLBACK_PROJECT
    suffix = Path(out).suffix.lower()
    edge["kind"] = "compile" if suffix in COMPILE_SUFFIXES else "link/custom"
    edge["target"] = target or edge["project"]
    # Display name: strip the CMakeFiles/<target>.dir/ noise.
    disp = out
    if m:
        disp = out[m.end():]
    edge["file"] = disp


# ---------------------------------------------------------------------------
# Snapshot I/O
# ---------------------------------------------------------------------------

def snapshot_dir(preset: str) -> Path:
    return DEFAULT_OUT / preset


def git_info() -> dict:
    def run(*args: str) -> str:
        return subprocess.run(
            ["git", "-C", str(REPO_ROOT), *args],
            capture_output=True, text=True, check=True,
        ).stdout.strip()

    info = {"head": run("rev-parse", "HEAD"), "submodules": {}}
    for line in run("submodule", "status").splitlines():
        line = line.strip()
        if not line:
            continue
        sha = line[:40]
        path = line[41:].split()[0] if len(line) > 41 else ""
        if path:
            info["submodules"][path] = sha
    return info


def snapshot_path(preset: str, label: str | None) -> Path:
    stamp = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H%M%SZ")
    name = f"{stamp}-{label}.json" if label else f"{stamp}.json"
    return snapshot_dir(preset) / name


def cmd_output(*args: str, cwd: Path) -> str:
    return subprocess.run(args, cwd=str(cwd), capture_output=True, text=True, check=True).stdout.strip()


def collect_meta(build_dir: Path, preset: str, jobs: int, cmd: str, wall_s: float) -> dict:
    cache = build_dir / "CMakeCache.txt"
    build_type, compiler = "", "unknown"
    compiler_path = ""
    if cache.exists():
        for line in cache.read_text(errors="replace").splitlines():
            if line.startswith("CMAKE_BUILD_TYPE:"):
                build_type = line.split("=", 1)[1].strip()
            elif line.startswith("CMAKE_CXX_COMPILER:"):
                compiler_path = line.split("=", 1)[1].strip()
    if compiler_path:
        try:
            first = cmd_output(compiler_path, "--version", cwd=build_dir).strip()
            compiler = first.splitlines()[0]
        except (OSError, subprocess.CalledProcessError):
            compiler = compiler_path
    return {
        "preset": preset,
        "build_type": build_type,
        "compiler": compiler,
        "nproc": jobs,
        "git_head": git_info()["head"],
        "submodules": git_info()["submodules"],
        "started_at": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "wall_s": round(wall_s, 3),
        "cmd": cmd,
    }


# ---------------------------------------------------------------------------
# Reporting
# ---------------------------------------------------------------------------

def fmt_s(x: float) -> str:
    return f"{x:7.2f}s"


def print_report(edges: list[dict], meta: dict, top: int) -> None:
    wall = meta["wall_s"]
    compile_time = sum(e["dur_s"] for e in edges if e["kind"] == "compile")
    print(f"=== {meta['preset']} — {meta['started_at']} — {meta['compiler']}"
          f" — wall {wall:.1f}s (Σ compile {compile_time:.1f}s, parallelism"
          f" {compile_time / wall if wall else 0:.1f}x) ===")

    # Per-project summary
    by_project: dict[str, float] = {}
    for e in edges:
        by_project[e["project"]] = by_project.get(e["project"], 0.0) + e["dur_s"]
    print(f"\n {'per-project':<38}{'time':>9}  share of Σ compile")
    total = sum(by_project.values()) or 1.0
    for name, t in sorted(by_project.items(), key=lambda kv: -kv[1]):
        bar = "█" * int(round(40 * t / total))
        print(f" {name:<38}{fmt_s(t)}  {100 * t / total:4.1f}% {bar}")

    # Top TUs
    compiles = sorted((e for e in edges if e["kind"] == "compile"),
                      key=lambda e: -e["dur_s"])[:top]
    print(f"\n top {len(compiles)} TUs")
    for e in compiles:
        print(f" {fmt_s(e['dur_s'])}  {e['project']:<20}{e['target'][:24]:<26}{e['file']}")
    print("\n PCH generation (`.gch`) is part of 'compile' and runs once per target.")


# ---------------------------------------------------------------------------
# Commands
# ---------------------------------------------------------------------------

def cmd_record(args: argparse.Namespace) -> int:
    build_dir = REPO_ROOT / "out" / "build" / args.preset
    if not (build_dir / "CMakeCache.txt").exists():
        print(f"error: {build_dir} is not configured. Run: cmake --preset {args.preset}",
              file=sys.stderr)
        return 1
    jobs = args.jobs or os.cpu_count() or 4
    build_cmd = ["cmake", "--build", str(build_dir), "-j", str(jobs)]

    log = build_dir / ".ninja_log"
    if log.exists():  # truncate so post-build log contains only this run
        log.write_text("")
    if args.clean:
        print("cleaning build tree ...")
        subprocess.run(["cmake", "--build", str(build_dir),
                        "--target", "clean"], check=True)

    t0 = time.perf_counter()
    rc = subprocess.run(build_cmd).returncode
    wall_s = time.perf_counter() - t0
    if rc != 0:
        print(f"error: build failed with exit code {rc}", file=sys.stderr)
        return rc

    edges = parse_ninja_log(build_dir)
    for e in edges:
        classify(e)
    meta = collect_meta(build_dir, args.preset, jobs,
                        " ".join(build_cmd), wall_s)

    out_path = snapshot_path(args.preset, args.label)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps({"meta": meta, "edges": edges}, indent=1))
    (out_path.parent / "LATEST").write_text(out_path.name + "\n")

    print_report(edges, meta, args.top)
    print(f"\n snapshot: {out_path.relative_to(REPO_ROOT)}")
    return 0


def load_snapshot(path: Path) -> dict:
    snap = json.loads(path.read_text())
    if not snap["meta"].get("nproc"):
        raise ValueError(f"{path} is not a snapshot from this tool")
    snaps = {e["output"]: e for e in snap["edges"]}
    return {"meta": snap["meta"], "by_output": snaps, "path": str(path)}


def parse_baseline_arg(arg: str, preset: str) -> Path:
    p = Path(arg)
    if p.suffix == ".json":
        return p if p.is_absolute() else (REPO_ROOT / p if p.exists() else snapshot_dir(preset) / p)
    # bare label or empty → directory listing
    d = snapshot_dir(preset)
    if p.exists() and d == p.parent:
        return d / p.as_posix()
    return d / p.as_posix()


def cmd_compare(args: argparse.Namespace) -> int:
    d = snapshot_dir(args.preset)
    latest = d / (d / "LATEST").read_text().strip() if (d / "LATEST").exists() else None
    cur_path = parse_baseline_arg(args.with_snapshot, args.preset) if args.with_snapshot else latest
    base_path = parse_baseline_arg(args.baseline, args.preset) if args.baseline else latest
    if args.baseline is None and args.with_snapshot is None:
        print("compare needs both a candidate and a baseline; pass --baseline (and "
              "optionally --with).  With only --with, LATEST is used as the baseline.",
              file=sys.stderr)
        return 1
    if not cur_path.exists():
        print(f"error: candidate snapshot not found: {cur_path}", file=sys.stderr)
        return 1
    if not base_path.exists():
        print(f"error: baseline snapshot not found: {base_path}", file=sys.stderr)
        return 1

    cur = load_snapshot(cur_path)
    base = load_snapshot(base_path)
    for key in ("nproc", "compiler", "build_type"):
        if cur["meta"][key] != base["meta"][key]:
            print(f"warning: snapshot differs in {key}: "
                  f"(current) {cur['meta'][key]} vs (baseline) {base['meta'][key]}")
            if not args.force:
                print("refusing to compare; pass --force to override", file=sys.stderr)
                return 1

    th = args.threshold if args.threshold is not None else NOISE_THRESHOLD_S
    changes = []
    for out, e in cur["by_output"].items():
        b = base["by_output"].get(out)
        delta = e["dur_s"] - (b["dur_s"] if b else 0.0)
        if abs(delta) >= th:
            changes.append((delta, e["file"], e["project"], out not in base["by_output"]))
    for out, b in base["by_output"].items():
        if out not in cur["by_output"]:
            changes.append((-b["dur_s"], b["file"], b["project"], True))

    cur_wall = cur["meta"]["wall_s"]
    base_wall = base["meta"]["wall_s"]
    print(f"=== {args.preset}: wall {cur_wall:.1f}s vs {base_wall:.1f}s "
          f"(Δ {cur_wall - base_wall:+.1f}s) ===")
    print(f"   current: {cur['path']}\n   baseline: {base['path']}")
    n_new = sum(1 for c in changes if c[3])
    print(f" {len(changes) - n_new} changed, {n_new} added/removed "
          f"(threshold {th:.2f}s)\n")

    changes.sort(key=lambda c: -abs(c[0]))
    maxd = max((abs(c[0]) for c in changes[:args.top]), default=0.0) or 1.0
    print(f" {'Δ':>9}  file")
    for delta, file, project, new in changes[:args.top]:
        bar = "█" * min(20, int(round(20 * abs(delta) / maxd)))
        mark = "+" if new else " "
        print(f" {delta:+8.2f}s  {project:<20}{file} {bar}{mark}")

    # per-project totals
    def proj(snap: dict) -> dict:
        p: dict[str, float] = {}
        for e in snap["by_output"].values():
            p[e["project"]] = p.get(e["project"], 0.0) + e["dur_s"]
        return p

    pc, pb = proj(cur), proj(base)
    print(f"\n {'per-project':<38}{'current':>10}{'baseline':>10}{'Δ':>9}")
    for name in sorted(set(pc) | set(pb), key=lambda n: -(pc.get(n, 0.0))):
        print(f" {name[:38]:<38}{pc.get(name, 0.0):9.2f}s{pb.get(name, 0.0):9.2f}s"
              f"{pc.get(name, 0.0) - pb.get(name, 0.0):+8.2f}s")
    return 0


def cmd_report(args: argparse.Namespace) -> int:
    path = Path(args.src)
    if not path.exists():
        print(f"error: snapshot not found: {path}", file=sys.stderr)
        return 1
    snap = load_snapshot(path)
    edges = list(snap["by_output"].values())
    for e in edges:
        classify(e)
    print_report(edges, snap["meta"], args.top)
    return 0


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0],
                                 epilog=__doc__,)
    sub = ap.add_subparsers(dest="action", required=True)

    rec = sub.add_parser("record", help="run a build, parse timings, save a snapshot")
    rec.add_argument("--preset", required=True)
    rec.add_argument("--clean", action="store_true", help="clean build tree first")
    rec.add_argument("--label", help="name for the snapshot file")
    rec.add_argument("--jobs", type=int, help="parallel jobs (default: nproc)")
    rec.add_argument("--top", type=int, default=25, help="rows in the top-TU table")
    rec.set_defaults(func=cmd_record)

    cmp_ = sub.add_parser("compare", help="diff a snapshot against a baseline")
    cmp_.add_argument("--preset", required=True)
    cmp_.add_argument("--baseline", help="baseline snapshot: file path or bare filename in the preset dir (default: LATEST of --with)")
    cmp_.add_argument("--with", dest="with_snapshot",
                      help="candidate snapshot (default: LATEST)")
    cmp_.add_argument("--threshold", type=float, default=None,
                      help=f"min |Δs| to list (default {NOISE_THRESHOLD_S})")
    cmp_.add_argument("--top", type=int, default=40)
    cmp_.add_argument("--force", action="store_true",
                      help="compare even if nproc/compiler/build type differ")
    cmp_.set_defaults(func=cmd_compare)

    rep = sub.add_parser("report", help="re-print a saved snapshot")
    rep.add_argument("--from", dest="src", required=True)
    rep.add_argument("--top", type=int, default=25)
    rep.set_defaults(func=cmd_report)

    args = ap.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
