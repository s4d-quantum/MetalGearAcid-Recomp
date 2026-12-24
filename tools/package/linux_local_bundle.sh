#!/usr/bin/env bash
# Builds Metal Gear Acid from your own disc and makes a folder that runs by itself:
# dist/mga-remaster/. See --help. The work is done by linux_bundle.py beside this file.
set -euo pipefail

here=$(dirname -- "$(readlink -f -- "${BASH_SOURCE[0]}")")

if [[ $(uname -s) != Linux ]]; then
    echo "ERROR: this script is for Linux." >&2
    exit 1
fi
for python in python3 python3.14 python3.13 python3.12 python3.11; do
    if command -v "$python" >/dev/null &&
        "$python" -c 'import sys; sys.exit(sys.version_info < (3, 11))'; then
        exec "$python" "$here/linux_bundle.py" "$@"
    fi
done
echo "ERROR: Python 3.11 or newer is required." >&2
exit 1
