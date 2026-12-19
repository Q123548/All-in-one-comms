#!/bin/bash

set -e

# ==============================
# WiFi Configuration
# ==============================

WLAN="wlx549c6a0b3091"

BAND="5G"
BANDWIDTH="20"

CHANNEL2G="6"
CHANNEL5G="149"

# 根据设备实际使用地区修改
COUNTRY="CN"

# ==============================
# Parameter Selection
# ==============================

case "$BAND" in
    5G)
        CHANNEL="$CHANNEL5G"
        ;;
    2G)
        CHANNEL="$CHANNEL2G"
        ;;
    *)
        echo "Invalid band: $BAND"
        exit 1
        ;;
esac

case "$BANDWIDTH" in
    20)
        HTMODE="HT20"
        ;;
    40)
        HTMODE="HT40+"
        ;;
    *)
        echo "Invalid bandwidth: $BANDWIDTH"
        exit 1
        ;;
esac

# ==============================
# WiFi Initialization
# ==============================

sudo nmcli device set "$WLAN" managed no

sudo ip link set "$WLAN" down

sudo iw reg set "$COUNTRY"

sudo iw dev "$WLAN" set monitor otherbss

sudo ip link set "$WLAN" up

sudo iw dev "$WLAN" set channel "$CHANNEL" "$HTMODE"

# 部分 Monitor 驱动不支持此操作
sudo iw dev "$WLAN" set power_save off || true

# ==============================
# Status
# ==============================

echo "=============================="
echo "Interface : $WLAN"
echo "Band      : $BAND"
echo "Channel   : $CHANNEL"
echo "Bandwidth : $BANDWIDTH MHz"
echo "HT Mode   : $HTMODE"
echo "=============================="

iw dev "$WLAN" info
iw reg get
ip -s link show "$WLAN"