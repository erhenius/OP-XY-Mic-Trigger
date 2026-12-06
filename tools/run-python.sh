#!/bin/bash
set -eu

# Sweep2 uses Homebrew Python 3.12. Finder's PATH may only contain Apple's python3.
export PATH="/opt/homebrew/opt/python@3.12/bin:/opt/homebrew/bin:/usr/local/bin:$PATH"
for candidate in python3.12 python3 python3.14 python3.13 python3.11 \
    "/opt/homebrew/opt"/python@3.*/bin/python3.[0-9][0-9] \
    "/Library/Frameworks/Python.framework/Versions"/3.*/bin/python3; do
    python_bin=$(command -v "$candidate") || continue
    if "$python_bin" -c 'import platform, sys; sys.exit(0 if sys.version_info >= (3, 11) and (sys.platform != "darwin" or platform.machine() == "arm64") else 1)' >/dev/null 2>&1; then
        exec "$python_bin" -B -u "$@"
    fi
done
echo "Mic Triggers needs native Python 3.11 or newer. On Apple Silicon, install Homebrew python@3.12 and reopen this launcher." >&2
exit 1
