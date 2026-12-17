#!/usr/bin/env bash
# Run the API feature sweep (tests/api/feature_sweep.vbs) against the running SOLIDWORKS.
#   tests/run-api-sweep.sh [output parent]     (default: ~/Documents/sw-linux-tests/sweep)
# SOLIDWORKS must already be running (bin/solidworks) with no modal dialog open.
# Results: a new directory within the output parent with the report and saved/exported files.
# Exit status: 0 all checks passed, 1 checks failed, 2 the sweep could not complete.
set -euo pipefail
source "$(dirname "$(readlink -f "$0")")/../lib/common.sh"

incomplete() {
    swl_warn "$*"
    exit 2
}

swl_use_wine
export WINEDEBUG="${WINEDEBUG:--all}"

# The sweep temporarily changes application-wide preferences. Lock the prefix directory so
# aliases of the same prefix also conflict with this sweep and the Installation Manager.
exec {prefix_lock}<"$WINEPREFIX" || incomplete "could not open the Wine prefix: $WINEPREFIX"
flock -n -E 42 "$prefix_lock" || case $? in
    42) incomplete "another operation is using $WINEPREFIX" ;;
    *) incomplete "could not lock the Wine prefix: $WINEPREFIX" ;;
esac
trap 'exit 143' TERM

parent="${1:-$HOME/Documents/sw-linux-tests/sweep}"
mkdir -p -- "$parent" || incomplete "could not create the output directory: $parent"
parent=$(readlink -f -- "$parent") || incomplete "could not resolve the output directory"
out=$(mktemp -d -- "$parent/run-$(date +%Y%m%d-%H%M%S)-XXXXXXXX") || incomplete "could not create a run directory"
report="$out/sweep-results.txt"
swl_log "API sweep output: $out"

win_script=$(winepath -w "$SWL_REPO/tests/api/feature_sweep.vbs" {prefix_lock}<&-) || incomplete "could not convert the script path"
win_out=$(winepath -w "$out" {prefix_lock}<&-) || incomplete "could not convert the output path"
[[ -n "$win_script" && -n "$win_out" ]] || incomplete "winepath returned an empty path"
wine cscript //nologo "$win_script" "$win_out" {prefix_lock}<&- || incomplete "cscript failed (exit $?)"
exec {prefix_lock}<&-

[[ -s "$report" ]] || incomplete "the sweep did not write a report: $report"
summary=$(tail -n 1 -- "$report" | tr -d '\r') || incomplete "could not read the report: $report"
[[ "$summary" =~ ^TOTAL\ pass\ ([0-9]+)\ fail\ ([0-9]+)$ ]] || incomplete "the sweep did not reach its final summary: $report"
passed=${BASH_REMATCH[1]}
failed=${BASH_REMATCH[2]}
[[ "$passed" =~ [1-9] || "$failed" =~ [1-9] ]] || incomplete "the sweep reported zero checks: $report"

printf '\n%s\n' "$summary"
if [[ "$failed" =~ [1-9] ]]; then
    exit 1
fi
