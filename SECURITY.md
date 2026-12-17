# Security Policy

## Supported Versions

Security fixes are provided for the latest major release on `main`:

| Version | Supported |
|---|---|
| `2.0.x` (Freed V2) | Yes |
| `1.0.x` (Freed V1) | Security-critical fixes only (upgrade to `2.0.x` recommended) |

## Security Model & Scope

Freed executes native C17 shared libraries (`makhos_native*`, `makhos_endgame*`, `makhos_cpuid`), parses external files (NNUE `.mknnue` models, tablebase binaries, `.mkbook.gz` opening books, `.pgn`/`.pdn` and `.json` game records), and serves an optional local browser GUI (`http://127.0.0.1:8000`).

Areas in scope for security reports include:

- **Native memory safety:** buffer overflows, out-of-bounds reads/writes, integer overflows, or use-after-free in `native/*.c` when parsing models, tablebases, FEN/position strings, or UCI commands.
- **Release integrity & DLL loading:** bypassing SHA-256 verification or project-root containment in `makhos/gui_release.py`.
- **Local Web GUI server (`makhos/server.py`):** path traversal, arbitrary file read/write, or denial-of-service in `/api/save-game`, `/api/autosave-game`, `/api/pgn/parse`, or `/api/game/export-pgn`.
- **PDN/PGN & Opening Book parsing:** untrusted input causing crashes, unbounded memory/CPU consumption, or unexpected file access.

## Reporting a Vulnerability

Please **do not** open a public GitHub issue for security vulnerabilities.

Instead, report vulnerabilities privately via **GitHub Security Advisories**:
- Open the repository's **Security → Advisories → Report a vulnerability** page on `1112eee2/Freed`.

Please include:
1. Affected version / commit hash and OS / architecture.
2. Minimal reproduction steps or proof-of-concept input (e.g. malformed `.mknnue`, `.pgn`, or HTTP request).
3. Expected vs. actual behavior (and sanitizer / crash trace if available).

We aim to acknowledge reports within **72 hours** and coordinate a fix and disclosure timeline before publishing details.
