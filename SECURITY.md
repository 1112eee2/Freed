# Security Policy

## Supported Versions

Security fixes are provided for the latest major release on `main`:

| Version | Supported |
|---|---|
| `2.0.x` (Freed V2) | Yes |
| `1.0.x` (Freed V1) | Security-critical fixes only (upgrade to `2.0.x` recommended) |

## Security Model & Scope

Freed executes native C17 shared libraries (`makhos_native*`, `makhos_endgame*`, `makhos_cpuid`), parses external files (NNUE `.mknnue` models, tablebase binaries, `.mkbook.gz` opening books, and release manifests), and exposes a UCI-style text protocol over stdin/stdout (`makhos/uci.py`).

Areas in scope for security reports include:

- **Native memory safety:** buffer overflows, out-of-bounds reads/writes, integer overflows, or use-after-free in `native/*.c` when parsing models, tablebases, FEN/position strings, or search commands.
- **Release integrity & DLL loading:** bypassing SHA-256 verification or project-root containment in `makhos/gui_release.py`.
- **UCI protocol & Opening Book parsing:** untrusted input in `makhos/uci.py` or `makhos/opening_book.py` causing crashes, unbounded memory/CPU consumption, or unexpected file access.

## Reporting a Vulnerability

Please **do not** open a public GitHub issue for security vulnerabilities.

Instead, report vulnerabilities privately via **GitHub Security Advisories**:
- Open the repository's **Security → Advisories → Report a vulnerability** page on `1112eee2/Freed`.

Please include:
1. Affected version / commit hash and OS / architecture.
2. Minimal reproduction steps or proof-of-concept input (e.g. malformed `.mknnue`, `.mkbook.gz`, or UCI command sequence).
3. Expected vs. actual behavior (and sanitizer / crash trace if available).

We aim to acknowledge reports within **72 hours** and coordinate a fix and disclosure timeline before publishing details.
