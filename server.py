"""Freed (Thai Makhos engine) Web GUI Launcher.

Delegates directly to ``makhos.server.main`` so all CLI flags (including
``--isa``, ``--native-endgame``, ``--release-pointer``, ``--release-profile``)
stay single-sourced.
"""

import os
import sys

# Ensure repository root is on sys.path when invoked as a script.
root_dir = os.path.dirname(os.path.abspath(__file__))
if root_dir not in sys.path:
    sys.path.insert(0, root_dir)

from makhos.server import main

if __name__ == "__main__":
    raise SystemExit(main())
