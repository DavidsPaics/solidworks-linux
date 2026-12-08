#!/usr/bin/env bash
# Run the API feature sweep (tests/api/feature_sweep.vbs) against the running SOLIDWORKS.
#   tests/run-api-sweep.sh [output folder]     (default: ~/Documents/sw-linux-tests/sweep)
# SOLIDWORKS must already be running (bin/solidworks) with no modal dialog open.
# Results: <output folder>/sweep-results.txt plus the saved and exported files.
set -euo pipefail
source "$(dirname "$(readlink -f "$0")")/../lib/common.sh"
swl_use_wine
export WINEDEBUG="${WINEDEBUG:--all}"
out="${1:-$HOME/Documents/sw-linux-tests/sweep}"
mkdir -p "$out"
out="$(readlink -f "$out")"
wine cscript //nologo "$(winepath -w "$SWL_REPO/tests/api/feature_sweep.vbs")" "$(winepath -w "$out")"
echo
tr -d '\r' < "$out/sweep-results.txt" | grep -E '^(FAIL|TOTAL)' || true
