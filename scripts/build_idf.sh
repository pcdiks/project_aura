#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later

# Linux counterpart of scripts/build_idf.ps1: native ESP-IDF 6.1 build of one
# Aura profile. Build/reconfigure only; it never flashes, opens a serial port or
# resets a device. The Windows-only release artifact stamp is not written.
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: scripts/build_idf.sh [--profile 4_3|7_dual_i2c] [--idf-path DIR]
                            [--jobs N] [--action build|reconfigure]

  --profile   Display profile (default: 4_3).
  --idf-path  ESP-IDF v6.1 checkout (default: $IDF_PATH, else ~/esp/esp-idf-v6.1).
  --jobs      Parallel compile jobs, 1-32 (default: number of CPUs).
  --action    build or reconfigure (default: build).
EOF
}

fail() { echo "build_idf.sh: $*" >&2; exit 2; }

profile=4_3
idf_path=${IDF_PATH:-$HOME/esp/esp-idf-v6.1}
jobs=$(nproc)
action=build

while [[ $# -gt 0 ]]; do
    case "$1" in
        --profile) [[ $# -ge 2 ]] || fail "--profile needs a value"; profile=$2; shift 2 ;;
        --idf-path) [[ $# -ge 2 ]] || fail "--idf-path needs a value"; idf_path=$2; shift 2 ;;
        --jobs) [[ $# -ge 2 ]] || fail "--jobs needs a value"; jobs=$2; shift 2 ;;
        --action) [[ $# -ge 2 ]] || fail "--action needs a value"; action=$2; shift 2 ;;
        -h|--help) usage; exit 0 ;;
        *) usage >&2; fail "unknown argument: $1" ;;
    esac
done

case "$profile" in 4_3|7_dual_i2c) ;; *) fail "profile must be 4_3 or 7_dual_i2c" ;; esac
case "$action" in build|reconfigure) ;; *) fail "action must be build or reconfigure" ;; esac
[[ "$jobs" =~ ^[0-9]+$ && "$jobs" -ge 1 && "$jobs" -le 32 ]] || fail "jobs must be 1-32"
[[ -f "$idf_path/export.sh" ]] || fail "no ESP-IDF checkout at $idf_path"

project_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build_dir="$project_root/build-idf-$profile"

export IDF_PATH=$(cd "$idf_path" && pwd)
export IDF_PY_BUILD_JOBS=$jobs
# shellcheck disable=SC1091
. "$IDF_PATH/export.sh" >/dev/null
python_exe=$(command -v python)

cd "$project_root"
# Refresh identity before Ninja evaluates header dependencies after a commit.
"$python_exe" scripts/idf_prepare.py --profile "$profile" --build-dir "$build_dir"
"$python_exe" "$IDF_PATH/tools/idf.py" -B "$build_dir" \
    -D "AURA_PROFILE=$profile" -D "Python3_EXECUTABLE=$python_exe" "$action"
