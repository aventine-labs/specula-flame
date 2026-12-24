# Patent Boundary & Open-Core Audit (`specula-flame`)

**Repository:** `aventine-labs/specula-flame`  
**License:** `Apache-2.0`  
**Audit Status:** `CLEAN (OPEN-SOURCE SAFE)`  
**Proprietary Patent Overlap:** `NONE`

## Scope Verification

`specula-flame` implements strictly well-known, non-proprietary Linux performance profiling and visualization techniques:
1. Standard Linux kernel `perf_event_open(2)` hardware PMU counter reading (`PERF_COUNT_HW_CPU_CYCLES`, `INSTRUCTIONS`, `CACHE_REFERENCES`, `CACHE_MISSES`, `BRANCH_INSTRUCTIONS`, `BRANCH_MISSES`) with clean POSIX `CLOCK_MONOTONIC` / `getrusage(2)` fallback when unprivileged PMU access is disabled.
2. Publicly documented multi-threaded atomic cache-line contention microbenchmarks comparing packed 8-byte, 64-byte (`alignas(64)`), and 128-byte (`alignas(128)`) stride layouts to expose cache-line bouncing and adjacent-line spatial prefetcher contention.
3. Standard Brendan Gregg collapsed/folded stack parsing, zero-JavaScript Red/Blue differential SVG flamegraph generation, SARIF 2.1.0 output, and integer basis-point PR regression thresholds.

## Excluded Proprietary Subsystems

This repository contains **zero** code, schemas, proofs, parameters, or references to any Aventine Labs proprietary or patent-pending subsystem, including multi-node telemetry fleet federation, hardware scheduling governors, deterministic virtual-machine record/replay engines, enclave attestation vaults, or commercial cloud control planes.
