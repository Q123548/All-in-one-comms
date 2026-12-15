#!/usr/bin/env bash
set -euo pipefail

if [[ ${1:-} == --help ]]; then
    printf 'Usage: %s [interface [channel]]\nDefaults: wlx00e04c881201, channel 6, HT20.\n' "$0"
    exit 0
fi
if (( $# > 2 )); then
    printf 'Usage: %s [interface [channel]]\n' "$0" >&2
    exit 2
fi

exec bash "$(dirname -- "${BASH_SOURCE[0]}")/../scripts/setup_wifi.sh" "${1:-wlx00e04c881201}" "${2:-}"
