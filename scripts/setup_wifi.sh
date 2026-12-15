#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C

fail() {
    printf 'Wi-Fi setup: %s\n' "$*" >&2
    exit 1
}

(( EUID == 0 )) || fail "Run the endpoint setup script with sudo."
interface=$1
channel=${2:-6}
[[ $interface =~ ^[[:alnum:]_.-]+$ ]] || fail "Invalid interface name: $interface"
[[ $channel =~ ^[1-9][0-9]{0,2}$ ]] || fail "Invalid Wi-Fi channel: $channel"
command -v ip >/dev/null && command -v iw >/dev/null || fail "Install iproute2 and iw."
[[ -r /sys/class/net/$interface/type ]] || fail "Interface $interface does not exist."

route4=$(ip -4 route show default dev "$interface")
route6=$(ip -6 route show default dev "$interface")
[[ -z $route4 && -z $route6 ]] || fail "$interface is used by a default route."

original_info=$(iw dev "$interface" info)
original_mode=$(awk '$1 == "type" {print $2; exit}' <<< "$original_info")
case $original_mode in
    managed|monitor) ;;
    *) fail "$interface has an unsupported starting mode: $original_mode" ;;
esac
original_link=$(ip -o link show dev "$interface")
originally_up=false
if [[ $original_link =~ \<([^\>]+)\> && ,${BASH_REMATCH[1]}, == *,UP,* ]]; then
    originally_up=true
fi

is_monitor() {
    [[ $(<"/sys/class/net/$interface/type") == 803 ]] || return 1
    local info
    if command -v iwconfig >/dev/null; then
        info=$(iwconfig "$interface" 2>/dev/null || true)
        case $info in
            *Mode:Monitor*) return 0 ;;
            *Mode:*) return 1 ;;
        esac
    fi
    info=$(iw dev "$interface" info) || return 1
    grep -Eq '^[[:space:]]*type monitor$' <<< "$info"
}

restore_nm=false
changed_link=false
rollback() {
    if $changed_link; then
        if [[ $original_mode == managed ]]; then
            iw dev "$interface" set type managed 2>/dev/null || true
            if [[ $(<"/sys/class/net/$interface/type") != 1 ]] && command -v iwconfig >/dev/null; then
                iwconfig "$interface" mode managed || true
            fi
        fi
        if $originally_up; then
            ip link set dev "$interface" up || true
        else
            ip link set dev "$interface" down || true
        fi
    fi
    if $restore_nm; then
        nmcli device set "$interface" managed yes || true
    fi
}
trap rollback EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

if command -v nmcli >/dev/null; then
    nm_state=$(nmcli -g GENERAL.STATE device show "$interface" 2>/dev/null || true)
    if [[ -n $nm_state && ${nm_state%% *} != 10 ]]; then
        restore_nm=true
        nmcli device set "$interface" managed no
        for attempt in {1..20}; do
            nm_state=$(nmcli -g GENERAL.STATE device show "$interface")
            [[ ${nm_state%% *} == 10 ]] && break
            sleep 0.15
        done
        [[ ${nm_state%% *} == 10 ]] || fail "NetworkManager still manages $interface."
    fi
fi

changed_link=true
if ! is_monitor; then
    ip link set dev "$interface" down
    iw dev "$interface" set type monitor || true
fi
ip link set dev "$interface" up
sleep 0.3

if ! is_monitor; then
    # Some Realtek drivers reset the mode while bringing the interface up.
    iw dev "$interface" set type monitor || true
    if ! is_monitor && command -v iwconfig >/dev/null; then
        iwconfig "$interface" mode monitor || true
    fi
fi

if ! is_monitor; then
    iw dev "$interface" info >&2
    fail "$interface did not enter monitor mode with radiotap."
fi

iw dev "$interface" set channel "$channel" HT20
sleep 0.3
is_monitor || fail "$interface left monitor mode after setting the channel."
final_info=$(iw dev "$interface" info)
if ! grep -Eq "^[[:space:]]*channel $channel .*width: 20 MHz" <<< "$final_info"; then
    printf '%s\n' "$final_info" >&2
    fail "$interface did not report channel $channel at 20 MHz."
fi

trap - EXIT INT TERM
printf '%s\n' "$final_info"
printf 'Ready: %s, channel %s, 20 MHz, radiotap monitor.\n' "$interface" "$channel"
