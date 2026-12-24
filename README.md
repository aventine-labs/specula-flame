# specula-flame

[![CI](https://github.com/aventine-labs/specula-flame/actions/workflows/ci.yml/badge.svg)](https://github.com/aventine-labs/specula-flame/actions/workflows/ci.yml)
[![OpenSSF Scorecard](https://api.scorecard.dev/projects/github.com/aventine-labs/specula-flame/badge)](https://scorecard.dev/viewer/?uri=github.com/aventine-labs/specula-flame)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](LICENSE)

**Zero-dependency native C++20 Linux PMU hardware-counter profiler, 64B vs 128B false-sharing crucible, and Red/Blue differential flamegraph PR regression gate.**

Catch cache-line bouncing, adjacent-line spatial prefetcher stalls (why `alignas(64)` can still bleed throughput on modern multi-core CPUs), and CPU/stack regressions in pull requests with a single stripped binary linking only `libc` + `libm` + `libpthread` (`0` external libraries, `0` JVM/Python/Node runtime, `0` telemetry).

```bash
# Build strictly zero-dependency binary (Linux or macOS)
make build

# Run the 1-second live 8B vs 64B vs 128B false-sharing crucible on YOUR CPU
./bin/specula-flame crucible

# Profile any command with Linux perf_event_open(2) hardware PMU counters (cycles, IPC, cache/branch misses)
./bin/specula-flame stat -- ./my_benchmark

# Diff two folded-stack profiles (perf/dtrace/cargo-flamegraph), render a zero-JS Red/Blue SVG, emit SARIF 2.1.0, and fail CI on >5% regression
./bin/specula-flame diff \
  --base baseline.folded \
  --head candidate.folded \
  --max-regression-pct 5.0 \
  --svg diff_flamegraph.svg \
  --sarif regression.sarif \
  --json
```

---

## Why `specula-flame`?

1. **Why `alignas(64)` Still Bleeds Performance:** Many high-performance C++/Rust structs pad hot atomics to 64 bytes (`std::hardware_destructive_interference_size`), assuming one cache line prevents false sharing. Modern x86-64 L2 spatial prefetchers frequently fetch 128-byte aligned pairs, causing two adjacent 64-byte slots written by separate cores to ping-pong across caches. `./bin/specula-flame crucible` measures `packed_8b`, `alignas(64)`, and `alignas(128)` side-by-side on your own silicon in under 1 second.
2. **Hardware Counters Without Heavy Frameworks:** Uses direct Linux `syscall(SYS_perf_event_open)` (`PERF_COUNT_HW_CPU_CYCLES`, `INSTRUCTIONS`, `CACHE_REFERENCES`, `CACHE_MISSES`, `BRANCH_INSTRUCTIONS`, `BRANCH_MISSES`) with automatic `CLOCK_MONOTONIC` + `getrusage` fallback on unprivileged CI runners or macOS.
3. **Zero-JS Differential Flamegraphs & Fail-Closed PR Gating:** Reads standard Brendan Gregg folded stacks (`a;b;c 42`), renders self-contained zero-JavaScript Red (regression) / Blue (improvement) SVG flamegraphs, emits GitHub Code Scanning SARIF 2.1.0, and enforces overflow-free basis-point regression verdicts backed by a Z3-verified decision kernel (`src/aegis/specula_flame_gate_kernel.aeg`).

---

## GitHub Action (Fail PRs on Real CPU Regressions)

```yaml
- name: Differential Flamegraph Regression Gate
  uses: aventine-labs/specula-flame@v0.1.0
  with:
    mode: diff
    base: profiles/main.folded
    head: profiles/pr.folded
    max-regression-pct: '5.0'
    svg-out: artifacts/diff_flamegraph.svg
    sarif-out: artifacts/specula-flame.sarif
```

---

## Build & Verify From Source

Requirements: `g++` or `clang++` (C++20). Zero third-party libraries.

```bash
git clone https://github.com/aventine-labs/specula-flame.git
cd specula-flame
make lint
make build
make test
```

`make test` compiles and executes the independent 6-mutant oracle (`test/specula_flame_arch30_oracle.cpp`) under both `ASan+UBSan+LSan` and `-O3`, verifying:
- `M-SF-1`: Clean baseline vs improved folded stacks pass with valid zero-JS Red/Blue SVG & SARIF 2.1.0 output.
- `M-SF-2`: Total sample regression exceeding `--max-regression-pct` fails closed (`exit 2`, verdict `-331003`) and flags SARIF error.
- `M-SF-3`: Single hot-frame regression hidden under flat total fails closed (`exit 2`, verdict `-331004`).
- `M-SF-4`: Malformed/empty folded-stack input fails closed (`-331001` / `-331002`).
- `M-SF-5`: Live `crucible` executes real 8B / 64B / 128B multi-threaded atomic contention measurements and `stat -- /bin/true` captures real execution timing/PMU telemetry.
- `M-SF-6`: `5,000` differential property vectors match the Z3-verified Facility-331 verdict kernel bit-for-bit across boundary thresholds.

---

## Honest Scope & Boundaries

- When Linux `kernel.perf_event_paranoid > 1` (common inside restricted cloud CI containers), hardware PMU counters are blocked by the host kernel; `specula-flame` explicitly reports `"pmuMode":"monotonic_clock_fallback"` instead of fabricating cycle/IPC counts.
- `crucible` measures real multi-threaded atomic fetch-add contention on the executing machine; single-vCPU containers without multi-core scheduling will not exhibit multi-core cache-coherency bounces.

---

## License, Security & Patent Boundary

- **License:** Apache License, Version 2.0 ([LICENSE](LICENSE)).
- **Patent Boundary:** Audited with `NONE` overlap across all 24 filed Aventine Labs LLC USPTO provisional patent applications; see [PATENT_BOUNDARY_AUDIT.md](PATENT_BOUNDARY_AUDIT.md).
- **Security Policy:** See [SECURITY.md](SECURITY.md).
