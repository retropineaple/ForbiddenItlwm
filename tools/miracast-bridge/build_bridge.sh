#!/bin/sh
set -eu
DIR="$(cd "$(dirname "$0")" && pwd)"
export TMPDIR="/tmp"
mkdir -p /tmp/swift_modcache

# Build libairplay_core.a (pure-C UxPlay AirPlay receiver + native macOS CoreFoundation/CommonCrypto shims)
if [ ! -f "$DIR/libairplay_core.a" ] || [ "${REBUILD_AIRPLAY_C:-0}" = "1" ]; then
  python3 - "$DIR" <<'PY'
import os, sys, subprocess, glob
base = sys.argv[1]
objdir = "/tmp/airplay_core_objs"
os.makedirs(objdir, exist_ok=True)
c_files = (
    sorted(glob.glob(f"{base}/airplay_core/*.c")) +
    sorted(glob.glob(f"{base}/airplay_core/dns_sd/*.c")) +
    sorted(glob.glob(f"{base}/airplay_core/fairplay_v2/*.c")) +
    sorted(glob.glob(f"{base}/airplay_core/playfair/*.c")) +
    sorted(glob.glob(f"{base}/airplay_core/llhttp/*.c")) +
    sorted(glob.glob(f"{base}/airplay_shims/*.c"))
)
objs = []
for f in c_files:
    rel = os.path.relpath(f, base).replace("/", "_")
    obj = os.path.join(objdir, rel + ".o")
    cmd = [
        "clang", "-O2", "-c",
        "-DPLIST_210", "-DPLIST_230",
        "-Wno-deprecated-declarations",
        "-Wno-unused-variable",
        "-Wno-unused-function",
        f"-I{base}/airplay_shims",
        f"-I{base}/airplay_core",
        f"-I{base}/airplay_core/llhttp",
        f"-I{base}/airplay_core/playfair",
        f"-I{base}/airplay_core/fairplay_v2",
        f, "-o", obj
    ]
    subprocess.run(cmd, check=True)
    objs.append(obj)
lib = os.path.join(base, "libairplay_core.a")
subprocess.run(["ar", "rcs", lib] + objs, check=True)
print(f"Built {lib} ({len(objs)} C objects)")
PY
fi

swiftc -O \
  -module-cache-path /tmp/swift_modcache \
  -import-objc-header "$DIR/miracast_bridging.h" \
  -Xcc "-I$DIR/airplay_shims" \
  -Xcc "-I$DIR/airplay_core" \
  -Xcc -DPLIST_210 \
  -Xcc -DPLIST_230 \
  -framework Foundation \
  -framework CoreFoundation \
  -framework CryptoKit \
  -framework CoreVideo \
  -framework CoreMedia \
  -framework VideoToolbox \
  -framework AudioToolbox \
  -framework ScreenCaptureKit \
  -framework IOKit \
  -framework Security \
  "$DIR/libairplay_core.a" \
  "$DIR/AirPlayCryptoShim.swift" \
  "$DIR/MPEGTSMuxer.swift" \
  "$DIR/WFDRTSPServer.swift" \
  "$DIR/MediaCaptureEncoder.swift" \
  "$DIR/P2PController.swift" \
  "$DIR/P2PCrypto.swift" \
  "$DIR/P2PHandshake.swift" \
  "$DIR/UtunBridge.swift" \
  "$DIR/AirPlayMiracastBridge.swift" \
  "$DIR/main.swift" \
  -o "$DIR/miracast-bridge"
echo "Built $DIR/miracast-bridge"
