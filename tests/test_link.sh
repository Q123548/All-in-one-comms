#!/usr/bin/env bash
set -euo pipefail

if [[ ${1:-} == --help ]]; then
    printf 'Usage: %s [tx-interface [rx-interface [channel]]]\n' "$0"
    printf 'Defaults: wlx00e04c881201, wlx549c6a0b3091, channel 6, built-in test keys.\n'
    exit 0
fi
if (( $# > 3 )); then
    printf 'Usage: %s [tx-interface [rx-interface [channel]]]\n' "$0" >&2
    exit 2
fi

tx=${1:-wlx00e04c881201}
rx=${2:-wlx549c6a0b3091}
channel=${3:-6}
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
drone=$root/drone/build/pc/drone
gs=$root/gs/build/pc/gs

if [[ $tx == "$rx" ]]; then
    echo "Use two different Wi-Fi interfaces." >&2
    exit 2
fi
if (( EUID != 0 )); then
    echo "Run this test with sudo to configure the interfaces and open raw sockets." >&2
    exit 2
fi
if [[ ! -x $drone || ! -x $gs ]]; then
    echo "Build the drone and gs pc targets before running this test." >&2
    exit 2
fi

bash "$root/gs/setup_wifi.sh" "$rx" "$channel"
bash "$root/drone/setup_wifi.sh" "$tx" "$channel"

scratch=$(mktemp -d "${TMPDIR:-/tmp}/wfb-link.XXXXXXXX")
marker="wfb-link-test-${scratch##*.}"
gs_pid=
cleanup() {
    if [[ -n $gs_pid ]]; then
        kill "$gs_pid" 2>/dev/null || true
        wait "$gs_pid" 2>/dev/null || true
    fi
    rm -f -- "$scratch/payload" "$scratch/rx.log" "$scratch/tx.log"
    rmdir -- "$scratch"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

fail() {
    printf 'FAIL: %s\n' "$1" >&2
    for log in tx.log rx.log; do
        if [[ -s $scratch/$log ]]; then
            printf '\n%s\n' "$log" >&2
            tail -n 20 "$scratch/$log" >&2
        fi
    done
    exit 1
}

timeout 12 "$gs" "$rx" >"$scratch/payload" 2>"$scratch/rx.log" &
gs_pid=$!
for attempt in {1..20}; do
    if grep -q $'\tPKT\t' "$scratch/rx.log"; then
        break
    fi
    kill -0 "$gs_pid" 2>/dev/null || fail "gs exited during startup."
    sleep 0.15
done
grep -q $'\tPKT\t' "$scratch/rx.log" || fail "gs did not report that capture started."

for attempt in {1..5}; do
    kill -0 "$gs_pid" 2>/dev/null || fail "gs exited before the payload was received."
    timeout 1 "$drone" "$tx" "$marker" >>"$scratch/tx.log" 2>&1 || fail "drone could not send the test payload."
    for poll in {1..5}; do
        if grep -aFq -- "$marker" "$scratch/payload"; then
            printf 'PASS: gs decoded %s (%s -> %s, channel %s).\n' "$marker" "$tx" "$rx" "$channel"
            exit 0
        fi
        sleep 0.1
    done
done

fail "gs did not decode the expected test payload."
