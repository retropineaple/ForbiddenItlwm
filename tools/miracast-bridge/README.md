# ForbiddenItlwm Native Miracast / Wi-Fi Display Bridge (`forbidden-miracastd`)

Native macOS **Control Center → Screen Mirroring & Extended Display** bridge for Wi-Fi Direct / Miracast TVs (tested live on **Intel AX201 CNVi `8086:02f0`** + **macOS 26 Tahoe** + **LG `43LM6300PSB` webOS TV**), built with **zero external dependencies** (native macOS frameworks only: `CoreFoundation`, `CommonCrypto`, `CryptoKit`, `VideoToolbox`, `AudioToolbox`, `IOKit`, `<dns_sd.h>`).

## Architecture

1. **Kernel Radio Plane (`ForbiddenItlwm.kext` → `ItlP2PService` / `ItlIwx.cpp`):**
   - Exposes `ItlP2PService` (`IOUserClient`, root-only, ABI v1) with **0% idle firmware overhead** (opt-out via `-noitlp2p`).
   - Allocates Intel firmware `MAC 3` (`P2P_DEVICE` / `P2P_CLIENT`), `STA 4` (GO peer), dedicated CCMP-128 key slots `10` (PTK) and `11` (GTK), and `kP2pRxMgmtCap = 64` / `kP2pRxDataCap = 64` ring buffers.
   - **Zero off-channel disruption on `en0`:** shares `PHY 0` whenever the Miracast GO operates on `en0`'s channel (e.g., 5 GHz ch 149) and preserves `MAC 3` inside `awdlCoexApply` so AWDL Bonjour browsing never drops the active P2P link.
   - Automatically resets P2P to `Idle` if the userspace daemon exits or crashes.

2. **Userspace Native Control Center Bridge (`forbidden-miracastd`):**
   - Registers `_airplay._tcp` + `_raop._tcp` on the active non-loopback `en0` interface (avoiding `lo0` so `AirPlayXPCHelper` displays the TV natively in Control Center → Screen Mirroring & System Settings → Displays).
   - Supports **Screen Mirroring**, **Extended Display ("Use as Separate Display")**, and **native macOS system audio + volume routing** (`AAC-ELD 44.1 kHz → 48 kHz MPEG-2 ADTS AAC-LC`).
   - Uses **Intel QuickSync hardware H.264 decode (`VTDecompressionSession`) + GPU letterbox (`VTPixelTransferSession`) + hardware H.264 encode (`VTCompressionSession`, 1080p60 High 4.2, 10 Mbps, 1s IDR GOP, live M13 IDR)** so Extended Display never suffers DPB corruption or gray artifacts when idle.
   - Implements full Wi-Fi Direct P2P Client (Provision Discovery, GO Negotiation, **Persistent P2P Invitation fast reconnect ~1.5s skipping WPS**, WSC 2.0 DH-1536 WPS-PBC M1–M8, IEEE 802.11i WPA2-PSK 4-Way Handshake, userspace DHCP/ARP + `utun` IPv4 bridge, and WFD R1 RTSP M1–M13 + MPEG-TS/RTP).
   - Recovers automatically across boot and sleep/wake via its `en0` network watchdog.

## Build & Install (Zero Homebrew Required)

```bash
cd tools/miracast-bridge
./build_bridge.sh

# Optional: discover nearby Miracast TVs and their P2P MAC
sudo ./miracast-bridge --p2p-discover --ch 11 --seconds 6

# Install permanent auto-start LaunchDaemon (explicit TV — 0% idle Wi-Fi scan overhead)
sudo ./install_daemon.sh --target 02:11:22:33:44:55 --name "Living Room TV (Miracast)"

# Or auto-discover the first Miracast TV at startup:
sudo ./install_daemon.sh --auto-discover
```

## Self-Tests

```bash
./miracast-bridge --airplay-self-test
./miracast-bridge --crypto-self-test
./miracast-bridge --self-test
```

## Credits & Licensing

`forbidden-miracastd` is a standalone userspace companion binary (not linked into `ForbiddenItlwm.kext`, which remains GPLv2):

- **AirPlay receiver core (`airplay_core/`)**: adapted from [UxPlay](https://github.com/FDH2/UxPlay) / ShairPlay (LGPL-2.1, copyright Juho Vähä-Herttua & fduncanh), with native macOS `CoreFoundation` / `CommonCrypto` / `CryptoKit` shims (`airplay_shims/`) eliminating OpenSSL, libplist, and GStreamer dependencies.
- **`airplay_core/playfair/`**: GPLv3 (see `airplay_core/playfair/LICENSE.md`).
- **`airplay_core/llhttp/`**: MIT (see `airplay_core/llhttp/LICENSE-MIT`).
- **Kernel P2P engine (`ItlP2PService`, `ItlIwx.cpp`, `ItlP2PProtocol.h`)**: self-contained in Commit 1 (`iwx: add Wi-Fi Direct (P2P / Miracast) firmware engine and ItlP2PService`) with zero dependency on `tools/miracast-bridge`.
