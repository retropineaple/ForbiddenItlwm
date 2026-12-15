#!/bin/sh
# Cleanly unloads and removes the org.forbiddenitlwm.miracastd LaunchDaemon.
set -eu

if [ "$(id -u)" -ne 0 ]; then
  echo "Please run with sudo: sudo $0"
  exit 1
fi

PLIST_DST="/Library/LaunchDaemons/org.forbiddenitlwm.miracastd.plist"
BIN_DST="/usr/local/libexec/forbidden-miracastd"

launchctl bootout system/org.forbiddenitlwm.miracastd 2>/dev/null || true
rm -f "$PLIST_DST" "$BIN_DST"
echo "[OK] org.forbiddenitlwm.miracastd removed."
