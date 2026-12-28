# Contributing to `specula-flame`

We welcome bug reports, PMU counter compatibility improvements across Linux kernels and CPU architectures, and differential flamegraph regression fixtures.

## Requirements

- ISO C++20 compiler (`g++ >= 11` or `clang++ >= 14`).
- Strictly zero external runtime dependencies (POSIX + C++20 STL only; no libcurl, Boost, Python, or Node runtime).
- Compile cleanly with `-Wall -Wextra -Werror`.

## Build & Verify Locally

```bash
make lint
make build
make test
```

## Contribution Rules

1. Never introduce JavaScript or unescaped raw XML into rendered SVG flamegraphs.
2. Never fabricate hardware PMU metrics when `perf_event_open(2)` is blocked by `kernel.perf_event_paranoid`; report `"pmuMode":"monotonic_clock_fallback"` honestly.
3. Every new regression-gate rule or folded-stack parser edge case must include a deterministic regression case and a fail-closed mutant check in `test/specula_flame_arch30_oracle.cpp`.
4. All contributions are licensed under Apache-2.0 ([LICENSE](LICENSE)).
