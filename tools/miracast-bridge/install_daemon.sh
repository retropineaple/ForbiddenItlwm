#!/bin/sh
# Installs forbidden-miracastd as a native macOS LaunchDaemon so Miracast TVs
# appear permanently in macOS Control Center -> Screen Mirroring & Displays
# with zero Terminal/sudo interaction after installation.
#
# Usage:
#   sudo ./install_daemon.sh --target 02:11:22:33:44:55 --name "Living Room TV (Miracast)"
#   sudo ./install_daemon.sh --auto-discover
set -eu

if [ "$(id -u)" -ne 0 ]; then
  echo "Please run with sudo: sudo $0 $*"
  exit 1
fi

DIR="$(cd "$(dirname "$0")" && pwd)"
TARGET=""
NAME=""
CH="11"
PORT="7100"
AUTO_DISCOVER="0"

while [ $# -gt 0 ]; do
  case "$1" in
    --target) TARGET="$2"; shift 2 ;;
    --name)   NAME="$2"; shift 2 ;;
    --ch)     CH="$2"; shift 2 ;;
    --port)   PORT="$2"; shift 2 ;;
    --auto-discover) AUTO_DISCOVER="1"; shift 1 ;;
    *) echo "Unknown argument: $1"; exit 1 ;;
  esac
done

if [ -z "$TARGET" ] && [ "$AUTO_DISCOVER" = "0" ]; then
  AUTO_DISCOVER="1"
fi

BIN_SRC="$DIR/miracast-bridge"
if [ ! -x "$BIN_SRC" ]; then
  echo "[install_daemon] Building forbidden-miracastd from source..."
  "$DIR/build_bridge.sh"
fi

BIN_DST="/usr/local/libexec/forbidden-miracastd"
PLIST_DST="/Library/LaunchDaemons/org.forbiddenitlwm.miracastd.plist"
LOG_PATH="/var/log/forbidden-miracastd.log"

mkdir -p /usr/local/libexec
install -m 0755 -o root -g wheel "$BIN_SRC" "$BIN_DST"

if [ "$AUTO_DISCOVER" = "1" ]; then
  EXTRA_ARGS="    <string>--auto-discover</string>"
else
  LABEL="${NAME:-Miracast TV}"
  EXTRA_ARGS="    <string>--target</string>
    <string>${TARGET}</string>
    <string>--name</string>
    <string>${LABEL}</string>
    <string>--ch</string>
    <string>${CH}</string>
    <string>--port</string>
    <string>${PORT}</string>"
fi

cat > "$PLIST_DST" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key>
  <string>org.forbiddenitlwm.miracastd</string>
  <key>ProgramArguments</key>
  <array>
    <string>${BIN_DST}</string>
    <string>--airplay-bridge</string>
${EXTRA_ARGS}
  </array>
  <key>RunAtLoad</key>
  <true/>
  <key>KeepAlive</key>
  <true/>
  <key>ThrottleInterval</key>
  <integer>5</integer>
  <key>ProcessType</key>
  <string>Interactive</string>
  <key>StandardOutPath</key>
  <string>${LOG_PATH}</string>
  <key>StandardErrorPath</key>
  <string>${LOG_PATH}</string>
</dict>
</plist>
EOF

chown root:wheel "$PLIST_DST"
chmod 0644 "$PLIST_DST"
plutil -lint "$PLIST_DST"

# Stop any previous instance cleanly and start immediately
launchctl bootout system/org.forbiddenitlwm.miracastd 2>/dev/null || true
sleep 1
launchctl bootstrap system "$PLIST_DST"
launchctl kickstart -k system/org.forbiddenitlwm.miracastd 2>/dev/null || true

echo "================================================================="
echo "[OK] forbidden-miracastd installed and running as a LaunchDaemon!"
echo "  Binary: ${BIN_DST}"
echo "  Plist:  ${PLIST_DST}"
echo "  Log:    ${LOG_PATH}"
echo "  Control Center -> Screen Mirroring now lists your TV natively"
echo "  at every macOS boot (and recovers automatically after sleep)."
echo "================================================================="
