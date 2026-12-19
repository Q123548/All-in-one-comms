#!/usr/bin/env bash
set -euo pipefail

cd -- "$(dirname -- "$0")"
iface=${1:-wlx549c6a0b3091}
if [[ ! -d "/sys/class/net/$iface" ]]; then
    echo "找不到接收网卡 $iface，当前网络接口：" >&2
    ls /sys/class/net >&2
    exit 1
fi
if [[ ! -x build/pc/gs ]]; then
    echo "缺少 gs/build/pc/gs，请先在项目根目录运行 bash build.sh" >&2
    exit 1
fi

radio_log=$(mktemp)
echo "RTP 接收网卡 $iface，日志 $radio_log" >&2
sudo -v
# Keep radio statistics available to the OSD and surface receiver errors live.
sudo ./build/pc/gs --rtp "$iface" - 814735 253 2> >(tee "$radio_log" | awk -F '\t' '$2 != "PKT" && $2 != "RX_ANT" {print; fflush()}' >&2) |
    ./osd.py --rtp --radio-log "$radio_log" "${@:2}"
