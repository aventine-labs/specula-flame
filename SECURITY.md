# Security Policy

## Reporting a Vulnerability

Please report security issues privately rather than opening a public GitHub issue:

- **GitHub Security Advisories:** Use the private "Report a vulnerability" button on the repository Security tab.
- **Email:** `security@aventinelabs.com`

Include the folded-stack input or command invocation, OS/compiler version, and expected vs actual verdict or sanitizer stack trace (`ASan`/`UBSan`). We acknowledge reports within 48 hours and add permanent regression mutants to our test oracle once patched.

## Security Design Guarantees

- Zero external runtime dependencies (`ISO C++20` STL + POSIX `fork`/`execvp`/`perf_event_open` only).
- Zero shell interpolation: all profiled commands passed after `--` execute via direct `execvp` argument vectors without invoking `/bin/sh`.
- Zero JavaScript in generated Red/Blue differential SVG flamegraphs (strict XML entity escaping on all frame labels).
- Zero outbound network requests or telemetry.
- Fail-closed regression verdict logic formally verified by Z3 (`src/aegis/specula_flame_gate_kernel.aeg`) and tested under `ASan + UBSan + LSan` and `-O3` against 6 live mutants (`M-SF-1..6`) and 5,000 differential property vectors.
