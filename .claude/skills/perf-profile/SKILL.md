---
name: perf-profile
description: Use for ANY PJ4 performance question on Linux — sluggish plot zooming, dropped frames, GUI jank, a file-load or startup that "got slower", a suspected perf regression from a commit, "why is this slow" — before running `perf record`/`perf report` on plotjuggler4, or when a perf.data recording needs per-thread, flat, flamegraph or time-window views.
---

# CPU profiling PJ4 with perf

## Overview

Recorded failure modes: a 523 MB DWARF `perf.data` where **every** `perf report` took
minutes; the hybrid-CPU event split silently hiding half the samples behind `| head`;
DWARF user-stacks unwinding to nothing through stripped Qt while LBR resolved full
chains into Qt / Mesa (`libgallium`). The rule: **count first,
record cheap and single-view, unwind exactly once, never re-process.**

Check `cat /proc/sys/kernel/perf_event_paranoid` first: the recipes below assume ≤1; at ≥3
(the Debian/Ubuntu default) even user-space sampling of your own PID needs `sudo` or
`sudo sysctl kernel.perf_event_paranoid=1` for the session. On hybrid Intel CPUs (P-cores +
E-cores), pin the process to one PMU (P-cores) with `taskset` so events do not split across
`cpu_core` and `cpu_atom`.

## Step -1 — Cheap wall-clock or Gate A benchmark before any capture

A suspected regression ("load got several times slower since commit X") is settled by
a number, not a profile. For rendering/frame-time regressions, run the Gate A benchmarks
under `scripts/perf/` (`gate_a.sh`, `gate_a_report.py`, `build_slot.sh`, exercising
`scene3d_frame_benchmark`, `plot_canvas_benchmark`, and `mixed_layout_benchmark`; `gate_par.sh`
is the parallel correctness/pixel-dump gate) first.
For load/startup regressions, run the same headless load through `./run.sh` on both builds
(never the bare binary: `run.sh` clears `QT_IM_MODULE` and sets `QT_PLUGIN_PATH`); profile
only if the delta is real:

```bash
/usr/bin/time -v ./run.sh --nosplash --layout <layout.pj4.xml> --exit-after-layout
#   -> "Elapsed (wall clock)" + "Maximum resident set size"; repeat on a worktree at the suspect base
```

## Step 0 — Environment (non-negotiable)

```bash
export DEBUGINFOD_URLS=          # Qt is stripped + absent from Ubuntu's server: leaving
                                 # this set re-queries the network every report (TTL 600s)
OUT=~/pjperf/$(date +%Y%m%d-%H%M%S); mkdir -p "$OUT"    # /home, NEVER /tmp (tmpfs=RAM)
```

## Step 0.5 — Count before you sample

```bash
PID=$(pgrep -x plotjuggler4)
perf top -p "$PID" -F 997                 # live triage, no file
perf stat -p "$PID" -I 1000               # this CPU emits TopdownL1 + IPC for free;
                                          # watch context-switches/s spike at the jank
```

## Step 1 — Attach and record (default: LBR)

```bash
taskset -acp <p-core-range> "$PID"   # on hybrid Intel CPUs: pin to P-cores -> ONE PMU -> no hybrid split (unpin to re-verify)
perf record -F 997 --call-graph lbr -N --switch-events -p "$PID" -o "$OUT/rec.data"
```

- `-F 997` — prime; never 999/1000 (aliases with 60/120/144 Hz refresh → skewed samples).
- `lbr` — no frame pointers needed; unwinds through stripped Qt/Mesa; ~20× smaller files.
- `-N` — don't copy the ~380 MB binary into `~/.debug`; repeated runs fill the disk.
- `--switch-events` — free, unprivileged off-CPU timeline (gaps in hotspot's per-thread view).
- Need >32 frames or a `main()`-rooted flame graph → `--call-graph dwarf,8192 -F 499` instead.
- Ask for ONE tight interaction (~10-20 s); note wall-clock start/stop for windowing.
- Few samples? `perf record -vv` shows the configured freq/period.

## Step 2 — The ONE unwind pass

```bash
perf script -i "$OUT/rec.data" --header --no-inline \
    -F comm,tid,time,event,ip,sym,dso > "$OUT/all.script"
```
`--inline` is on by default and is a top analysis cost — always `--no-inline`.
Sanity-check the events present (two `cpu_*` lines = the hybrid split is live):
`grep -oE 'cpu_(core|atom)/[a-z]+/[A-Za-z]*|task-clock' "$OUT/all.script" | sort | uniq -c`

## Step 3 — Views (text processing only from here)

`views.sh` beside this file: per-second histogram, per-thread counts, flat leaves,
per-TID leaves, time-window cut. Interactive: `hotspot "$OUT/rec.data"` (per-thread
timeline, drag a time range). Folded stacks without Perl:
`perf report -i "$OUT/rec.data" --no-inline --stdio -g folded,0` (`,0` — the default
0.5% threshold silently drops the tail). Caveat: LBR's 32-frame ceiling truncates
outer frames, so flame graphs render disconnected towers (hot sub-trees, still
readable); record DWARF when a rooted flame graph matters. Never pipe `perf report`
through `head` — each event section prints separately and you'll read only the first.

## Step 4 — Off-CPU when on-CPU explains nothing

Flat profile but frames still drop → the jank is a wait. `--switch-events` shows it as
gaps in hotspot's GUI-thread band. For the switch-out **stacks** without root
(`context-switches` is a software event): `perf record -e context-switches -c 1 -g
--call-graph lbr -p "$PID"`. Real wait-duration stacks need
`sudo offcputime-bpfcc -df -p "$PID" 30` — sudo prompts: hand it to the user.

## Step 5 — Interpretation checklist (Qt-specific), stop at first match

1. **Which thread?** PJ4 names none of its threads (`comm = plotjuggler4` for all);
   named ones are foreign: `<app>:gdrv0` = Mesa glthread, `QDBusConnection`, FFmpeg
   workers. Kernel frames print as raw `0xffffffff…` (kptr_restrict) — ignorable.
2. **GUI thread ≥ ~90% busy**, leaves in `PlotRhiGeometry` / `PlotRhiCanvas` / `SceneViewWidget` /
   Qwt / `QPainter` → event-loop saturation or per-frame rebuild churn. GPU plots render
   through `PlotRhiCanvas` (`QRhiWidget` + `PlotRhiGeometry`), falling back to raster
   `QwtPlotCanvas` under `--disable-opengl`, headless/offscreen QPA, when Preferences →
   Appearance → "GPU canvas:" (`Preferences::use_opengl`) is off, or after runtime QRhi
   fallback (`fallBackToRasterCanvas()`): check whether curve/overlay layers or text atlases
   are rebuilding every frame (missed `RevisionedSeries` caching or unnecessary full
   `replot()` instead of `replotOverlays()`), or whether raster fallback is active.
3. **GUI thread idle but janky** → off-CPU (Step 4): swapBuffers/vsync, QMutex, I/O.
4. **Heavy `gdrv0`/libgallium** → driver-side; cross-check `./run.sh --apitrace`.
5. **Workers hot, GUI starved** → record with `--latency`, report `--latency`
   (parallelism-weighted overhead finds the serialized critical path).

## Observed not to work on this machine (re-test if the condition changes)

Measured with perf 7.0.14 on an i7-13700H (hybrid, LBR depth 32), `perf_event_paranoid` 1, tracefs root-only.

- `perf record -a`, tracepoints (`sched:*`, `--filter`), `perf sched`, `perf trace`, `perf probe`: refused without
  root here (`perf_event_paranoid` 1, tracefs mode 0700). Re-test after relaxing either.
- `perf record --off-cpu`: this perf has `bpf_skeletons: OFF` (`perf version --build-options`); the flag parses,
  then refuses. Re-test with another perf build.
- `libunwind: OFF` in the same listing is not a fault: DWARF unwinding goes through libdw.
- Frame pointers in Qt: LBR already unwound through the stripped Qt, so a Qt rebuild with them was not needed for
  the recipes above (not tried).

Performance claims need numbers (see `verify-live`): before/after sample share of the
named symbol, or replot rate ≤60 Hz — and say which views actually ran.
