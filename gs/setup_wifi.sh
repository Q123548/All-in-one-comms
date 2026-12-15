#!/usr/bin/env bash
set -euo pipefail

if [[ ${1:-} == --help ]]; then
    printf 'Usage: %s [interface [channel]]\nDefaults: wlx549c6a0b3091, channel 6, HT20.\n' "$0"
    exit 0
fi
if (( $# > 2 )); then
    printf 'Usage: %s [interface [channel]]\n' "$0" >&2
    exit 2
fi

exec bash "$(dirname -- "${BASH_SOURCE[0]}")/../scripts/setup_wifi.sh" "${1:-wlx549c6a0b3091}" "${2:-}"
