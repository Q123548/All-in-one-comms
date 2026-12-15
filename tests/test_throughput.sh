#!/usr/bin/env bash
set -euo pipefail

if [[ ${1:-} == --help ]]; then
    printf 'Usage: %s [seconds [kbps [channel [tx-interface [rx-interface]]]]]\n' "$0"
    printf 'Defaults: 10 seconds, 3000 kbit/s, channel 6, wlx00e04c881201 -> wlx549c6a0b3091.\n'
    exit 0
fi
if (( $# > 5 )); then
    echo "Too many arguments. See --help." >&2
    exit 2
fi

duration=${1:-10}
rate=${2:-3000}
channel=${3:-6}
tx=${4:-wlx00e04c881201}
rx=${5:-wlx549c6a0b3091}
if [[ ! $duration =~ ^[1-9][0-9]?$ || ! $rate =~ ^[1-9][0-9]{0,4}$ ]] ||
   (( duration > 60 || rate > 50000 )); then
    echo "Use a duration of 1 to 60 seconds and a rate of 1 to 50000 kbit/s." >&2
    exit 2
fi
if [[ $tx == "$rx" ]]; then
    echo "Use two different Wi-Fi interfaces." >&2
    exit 2
fi
if (( EUID != 0 )); then
    echo "Run this test with sudo to configure the interfaces and open raw sockets." >&2
    exit 2
fi

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
drone=$root/drone/build/pc/drone
gs=$root/gs/build/pc/gs
if [[ ! -x $drone || ! -x $gs ]] || ! "$drone" --help | grep -q -- --benchmark; then
    echo "Build the current drone and gs pc targets before running this test." >&2
    exit 2
fi

bash "$root/gs/setup_wifi.sh" "$rx" "$channel"
bash "$root/drone/setup_wifi.sh" "$tx" "$channel"

# Use a fresh logical stream so ordinary WFB traffic is excluded from the counters.
link_id=$(( (RANDOM << 9) | (RANDOM & 511) ))
radio_port=254
scratch=$(mktemp -d "${TMPDIR:-/tmp}/wfb-throughput.XXXXXXXX")
gs_pid=
stop_receiver() {
    if [[ -n $gs_pid ]]; then
        kill "$gs_pid" 2>/dev/null || true
        wait "$gs_pid" 2>/dev/null || true
        gs_pid=
    fi
}
cleanup() {
    stop_receiver
    rm -f -- "$scratch"/{payload,rx.log,tx.log}
    rmdir -- "$scratch"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

fail() {
    printf 'FAIL: %s\n' "$1" >&2
    tail -n 15 "$scratch/tx.log" "$scratch/rx.log" >&2 || true
    exit 1
}

: >"$scratch/tx.log"
timeout "$((duration + 8))" "$gs" "$rx" - "$link_id" "$radio_port" >"$scratch/payload" 2>"$scratch/rx.log" &
gs_pid=$!
for attempt in {1..20}; do
    if grep -q $'\tPKT\t' "$scratch/rx.log"; then
        break
    fi
    kill -0 "$gs_pid" 2>/dev/null || fail "gs exited during startup."
    sleep 0.15
done
grep -q $'\tPKT\t' "$scratch/rx.log" || fail "gs did not report that capture started."

printf 'Measuring %s -> %s for %s seconds at %s kbit/s, channel %s.\n' "$tx" "$rx" "$duration" "$rate" "$channel"
timeout "$((duration + 3))" "$drone" --benchmark "$tx" "$duration" "$rate" "$link_id" "$radio_port" \
    >"$scratch/tx.log" 2>&1 || fail "drone could not complete the benchmark."

# Let late fragments arrive before closing the receiver and reading its payload.
sleep 0.5
kill -0 "$gs_pid" 2>/dev/null || fail "gs exited before the end of the measurement."
stop_receiver
summary=$(awk -F '\t' '$1 == "BENCHMARK" && NF == 5 { print $2, $3, $4, $5 }' "$scratch/tx.log")
[[ $summary =~ ^[0-9]+\ [0-9]+\ [0-9]+\ [0-9]+$ ]] || fail "Missing or invalid transmitter benchmark summary."
read -r tx_packets packet_size elapsed_us local_drops <<< "$summary"
rx_bytes=$(wc -c <"$scratch/payload")

if (( tx_packets == 0 || packet_size == 0 || elapsed_us == 0 ||
      rx_bytes % packet_size != 0 || rx_bytes > tx_packets * packet_size )); then
    fail "Inconsistent payload counters."
fi

awk -v packets="$tx_packets" -v size="$packet_size" -v rx_bytes="$rx_bytes" \
    -v elapsed="$elapsed_us" -v dropped="$local_drops" 'BEGIN {
    rx_packets = rx_bytes / size
    printf "TX payload offered: %.3f Mbit/s (%d packets)\n", packets * size * 8 / elapsed, packets
    printf "RX payload goodput: %.3f Mbit/s (%d packets)\n", rx_bytes * 8 / elapsed, rx_packets
    printf "Payload packet loss: %.2f%%\n", 100 * (packets - rx_packets) / packets
    printf "Local TX frame drops: %d (including session and FEC frames)\n", dropped
}'
(( rx_bytes > 0 )) || fail "No payload reached gs."
