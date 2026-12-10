#!/usr/bin/env python3
"""Exercise the opt-in Classix MathLib hook through Leopard's PPC Python."""

import os
from pathlib import Path
import subprocess
import sys


def main():
    cocaine, root = map(Path, sys.argv[1:])
    python = root / "usr/bin/python2.5"
    if not python.is_file():
        print("SKIP: Leopard Python is not installed")
        return 77
    for jit in ("0", "1"):
        for enabled in ("0", "1"):
            env = os.environ.copy()
            env.update(COCAINE_JIT=jit, COCAINE_NO_VIEWER="1", COCAINE_CLASSIX_MATH=enabled)
            result = subprocess.run(
                [str(cocaine), "-vv", "--arch", "ppc", "--sysroot", str(root), str(python),
                 "-c", "import math; print math.ceil(2.25), math.ceil(-2.25)"],
                env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=50,
            )
            calls = result.stderr.count("Classix MathLib ceil")
            if result.returncode or result.stdout.strip() != "3.0 -2.0" or (
                calls < 2 if enabled == "1" else calls != 0
            ):
                print("FAIL (COCAINE_JIT=%s, Classix=%s): exit %d\n%s\n%s" %
                      (jit, enabled, result.returncode, result.stdout, result.stderr), file=sys.stderr)
                return 1
            print("PASS Classix=%s (COCAINE_JIT=%s)" % (enabled, jit))
    return 0


if __name__ == "__main__":
    sys.exit(main())
