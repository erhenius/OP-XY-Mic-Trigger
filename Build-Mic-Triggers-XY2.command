#!/bin/bash
set -eu
kit_dir=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
exec /bin/bash "$kit_dir/tools/run-python.sh" "$kit_dir/tools/xy2_mac.py" "$@"
