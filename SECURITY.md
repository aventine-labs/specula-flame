# Security Policy

## Reporting a Vulnerability

Please report security issues privately rather than opening a public GitHub issue:

- **GitHub Security Advisories:** Use the private "Report a vulnerability" button on the repository Security tab.
- **Email:** `security@aventinelabs.com`

Include the C/C++ source or object snippet, compiler version/flags, and emitted disassembly where a constant-time violation was missed (false negative). We acknowledge reports within 48 hours.

## Security Design Guarantees

- Zero external runtime dependencies (`ISO C++20` STL + POSIX `fork`/`execvp`/`poll` only).
- Zero shell interpolation: all compiler and `objdump` invocations use direct `execvp` argument vectors with strict symbol character validation.
- Zero outbound network requests or telemetry.
- Fail-closed verdict logic formally verified by Z3 (`src/aegis/a3_ct_policy_kernel.aeg`) and tested under `ASan + UBSan` against 6 live `-O3` mutants (`M-CT-1..6`).
