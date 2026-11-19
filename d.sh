#!/usr/bin/env bash
set -u

VID="2207"
PID="350b"
INTERVAL="${1:-0.5}"
USBIP_BIN="$(command -v usbip || echo /usr/sbin/usbip)"

modprobe usbip-core 2>/dev/null || true
modprobe usbip-host 2>/dev/null || true

unbind_all() {
  local busid="$1"
  local intf driver

  # device-level driver
  if [ -L "/sys/bus/usb/devices/$busid/driver" ]; then
    driver=$(basename "$(readlink "/sys/bus/usb/devices/$busid/driver")")
    if [ "$driver" != "usbip-host" ]; then
      echo "$busid" > "/sys/bus/usb/drivers/$driver/unbind" 2>/dev/null || true
    fi
  fi

  # interface-level drivers
  for intf in /sys/bus/usb/devices/${busid}:*; do
    [ -L "$intf/driver" ] || continue
    driver=$(basename "$(readlink "$intf/driver")")
    if [ "$driver" != "usbip-host" ]; then
      echo "$(basename "$intf")" > "/sys/bus/usb/drivers/$driver/unbind" 2>/dev/null || true
    fi
  done
}

is_bound() {
  local busid="$1"
  [ -L "/sys/bus/usb/devices/$busid/driver" ] &&
    [ "$(basename "$(readlink "/sys/bus/usb/devices/$busid/driver")")" = "usbip-host" ]
}

while true; do
  found_busid=""
  for dev in /sys/bus/usb/devices/*; do
    [ -f "$dev/idVendor" ] && [ -f "$dev/idProduct" ] || continue
    v=$(tr -d '[:space:]' < "$dev/idVendor" | tr '[:upper:]' '[:lower:]')
    p=$(tr -d '[:space:]' < "$dev/idProduct" | tr '[:upper:]' '[:lower:]')
    if [ "$v" = "$VID" ] && [ "$p" = "$PID" ]; then
      busid=$(basename "$dev")
      case "$busid" in
        *:*) continue ;;
      esac
      found_busid="$busid"
      break
    fi
  done

  if [ -n "$found_busid" ] && [ -d "/sys/bus/usb/devices/$found_busid" ]; then
    sleep 0.5   # give enumeration a bit longer
    if [ -d "/sys/bus/usb/devices/$found_busid" ] && ! is_bound "$found_busid"; then
      unbind_all "$found_busid"
      sleep 0.1
      if out=$("$USBIP_BIN" bind -b "$found_busid" 2>&1); then
        echo "[$(date -Is)] Bound 2207:350b at busid=$found_busid"
      else
        echo "[$(date -Is)] Bind failed for $found_busid: $(echo "$out" | tr '\n' ' ')"
      fi
    fi
  fi

  sleep "$INTERVAL"
done
