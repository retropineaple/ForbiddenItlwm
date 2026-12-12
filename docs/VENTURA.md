# Ventura (macOS 13.7.8, 22H730)

The Ventura build is `python3 tools/build.py --target ventura`. It uses the same driver sources as every other
target. Everything Ventura-only sits behind `ITL_VENTURA` (`include/ItlVentura.hpp`), or in files only the Ventura
build includes, so the Tahoe, Sequoia and Sonoma kexts come out byte-identical with or without it.

## How Ventura differs

| | Sonoma and later | Ventura 22H730 |
|---|---|---|
| Station interface parent | `IO80211InfraProtocol` | `IO80211InfraInterface` (the driver keeps the name through a typedef) |
| AWDL interface parent | `IO80211AWDLProtocol` | `IO80211VirtualInterface` (same typedef approach) |
| Station ioctls | one virtual per ioctl (`getSSID`, ...) | `apple80211SkywalkRequest(request, ioctl, interface, data)` on the controller |
| AWDL ioctls | one virtual per ioctl on the AWDL protocol | the peer manager's `ioctl_internal`, ending in the controller's `apple80211VirtualRequest` (OFFLOAD_BEACONS and SOFTAP_TRIGGER_CSA: `apple80211SkywalkRequest` with the station interface) |
| Management frame pool | Tahoe and Sequoia: controller; Sonoma: virtual interface | virtual interface, as on Sonoma |
| `IOSkywalkPacket` | `getDataVirtualAddress` at 0x178 | at 0x160 (three slots fewer before it) |

## What is generated, and from what

Each tool takes Apple's 22H730 binaries as input. Those binaries never go into this repository. The tools write
only class layouts, slot numbers, ioctl numbers and buffer sizes.

| Output | Tool | Input |
|---|---|---|
| `include/Airport/macOS13/IOSkywalk*.h`, `IO80211*Interface.h`, `IO80211ControllerV2.h` | `tools/abi/gen_headers.py` (command below) | `tools/abi/native-vtables-22H730.json`, `tools/abi/extras-22H730.txt` |
| `tools/abi/native-vtables-22H730.json` | a vtable dump of the 22H730 kernel collection | IO80211Family, IOSkywalkFamily, IONetworkingFamily, kernel |
| `tools/abi/ioctl-names-22H730.json` | dumped from IO80211Family's `kIoctlNameTable` | IO80211Family |
| `tools/abi/ioctl-sizes-22H730.json` | `tools/abi/ventura_ioctl_sizes.py <IO80211Family> <kernel>`: the handler tables' buffers, and under `internal` every request IO80211Family's peer managers send | IO80211Family, kernel |
| `ForbiddenItlwm/AirportVenturaIOCTL.cpp` | `tools/gen_ventura_ioctl.py` | the driver's own handlers, the two JSON files above |

```
python3 -I tools/abi/gen_headers.py tools/abi/native-vtables-22H730.json include/Airport/macOS26 \
  include/Airport/macOS13 --extras=tools/abi/extras-22H730.txt \
  IOSkywalkInterface.h:IOSkywalkInterface:IOService:0xb8 \
  IOSkywalkNetworkInterface.h:IOSkywalkNetworkInterface:IOSkywalkInterface:0xd0:mExpansionData=0xc0 \
  IOSkywalkEthernetInterface.h:IOSkywalkEthernetInterface:IOSkywalkNetworkInterface:0x110:mExpansionData2=0x108 \
  IO80211SkywalkInterface.h:IO80211SkywalkInterface:IOSkywalkEthernetInterface:0x118 \
  IO80211InfraInterface.h:IO80211InfraInterface:IO80211SkywalkInterface:0x120 \
  IO80211VirtualInterface.h:IO80211VirtualInterface:IO80211SkywalkInterface:0x120 \
  IO80211ControllerV2.h:IO80211Controller:IOEthernetController:0x128
```

## Bringing a change over to Ventura

Most changes need nothing extra: the code is shared, and Ventura compiles it.

- **A new or changed handler** (`get<NAME>` / `set<NAME>` in `AirportItlwmSkywalkInterface`, `AirportItlwm` or
  `ItlAWDLInterface`): rerun `python3 tools/gen_ventura_ioctl.py`. It routes the handler if Ventura sends that
  ioctl. If the driver's structure is larger than the buffer Ventura passes, the generated code hands the
  handler a zeroed copy and returns only Ventura's bytes, so nothing overruns Ventura's buffer.
- **A new call into an Apple class**: if the method exists on Ventura, regenerate the `macOS13` headers. The
  generator types every slot the driver's sources name, so the new method gets a real declaration in the right
  slot. If the method doesn't exist on Ventura, the Ventura build fails to compile or link, which marks the spot.
  Put a Ventura branch there with `#ifdef ITL_VENTURA`.
- **Per-version code** (`#if __IO80211_TARGET == ...`): Ventura is `__MAC_13_0`. A branch with no Ventura case falls
  to Tahoe's `#else`, which is rarely right. Add an `ITL_VENTURA` case and say where its value comes from.
- **A new native offset or slot** (a field read from an Apple object, a vtable anchor): measure it on 22H730 too.
  Tahoe's or Sonoma's value is not evidence for Ventura.

Before calling a change done, check:

1. `python3 tools/build.py --target ventura` builds, and every symbol in `nm -u` of the kext is exported by
   22H730's kernel collection.
2. The three subclasses (`AirportItlwm`, `AirportItlwmSkywalkInterface`, `ItlAWDLInterface`) still match
   IO80211Controller (458 slots), IO80211InfraInterface (443) and IO80211VirtualInterface (640) slot for slot:
   `python3 tools/abi/audit_ventura.py build-ventura/obj` reports 0 mismatched for each.
3. A new bluetoothd site for BTLEAdvFixup gets its own 22H730 pattern in the `BTLEADV_VENTURA` sections, checked
   with `tests/btleadv_patterns.py --target ventura` against the 22H730 bluetoothd.
4. The other targets still build byte-identical to the same tree without the change, if the change was meant
   for Ventura alone.

## AirDrop requests

`AirportVenturaIOCTL.cpp` has three routes, all generated:

- Station requests (`apple80211SkywalkRequest` with the station interface): the handler-table buffers, size-checked.
- awdl0 requests from the handler tables (`apple80211SkywalkRequest` with the AWDL interface): `ItlAWDLInterface`'s
  handler, else the controller's, with the same size check.
- IO80211Family's own AWDL requests (`apple80211VirtualRequest`): `ItlAWDLInterface`'s handler, else the
  controller's (CARD_CAPABILITIES), else unsupported. Sonoma's `apple80211RouteInternal` and its
  `gInternalGet/SetHandlerTable` route in this same order. The requests with no AWDL or controller handler
  (CHANNELS_INFO, COUNTRY_CHANNELS_INFO, FORCED_ROAM_CONFIG, ranging and a few more) only reach
  `IO80211InfraProtocol` on Sonoma, so they are unsupported for awdl0 there too.

These requests carry no length, and some callers leave the length field unset. Their buffers go to the handler as
they are, as on Sonoma. Evidence: each of the 61 call sites in 22H730 was compared with the same function in Sonoma
14.8.9 23J631. In 54 of them, the fields written before the call sit at the same offsets from the buffer.
The other 7 were checked by hand:
- `sendUnicastMI` (OOB_REQUEST), `forceRoamToPeersAP` (FORCED_ROAM_CONFIG), and `enableAWDL` and `disableAWDL`
  (SYNC_ENABLED) fill the same buffer at the same offsets. The script misread writes made through a register or
  counted a neighbouring stack object.
- `configure` asks for CARD_CAPABILITIES twice instead of once, into the same peer manager field as Sonoma.
- `setSyncFramePeriod` has no Sonoma counterpart. It sends the same 24-byte `AWDL_SYNC_PARAMS` that
  `interfaceStateChange` sends on both versions.
- `enableAWDL`'s AF_SECONDARY_PAYLOAD_CAPABILITIES buffer is larger on Ventura: 24 zeroed bytes against Sonoma's 8.

Other native layouts the AirDrop path uses, checked on 22H730:
- The peer manager's data counters (`kItlAwdlPmRxOff`/`kItlAwdlPmTxOff`) are at Sonoma's offsets, 0x77c and 0x790.
  `IO80211AWDLPeerManager::updateServiceRegistrationStats` and `updatePacketStatsPerPeriod` read them there.
- The awdl0 registration info (0x130 bytes) matches what `AppleBCMWLANCore::createProxInterface` and
  `AppleBCMWLANProximityInterface::start` fill on 22H730: the type and flags, the `awdl` prefix, 0x40 headroom,
  MTU 1428 and the MAC at 0x108.
- Every Apple symbol the driver names by hand (`getPeerManager`, `IO80211AWDLPeerManager`'s vtable, the peer and
  packet record calls) is exported by 22H730.

## BTLEAdvFixup

`python3 tools/build_btleadv.py --target ventura` builds it with `-DBTLEADV_VENTURA`. Its 22H730 set sits in its own
`#elif defined(BTLEADV_VENTURA)` sections of `BTLEAdvFixup/BTLEAdvPatches.hpp`, so the other builds don't change. It
patches the same bluetoothd sites as Sonoma, found by the same log strings. What differs on 22H730:

- the capability queries are `callq *0x618(%rcx)` (advertising sets) and `callq *0x670(%rcx)` (extended scanning);
- the chipset field is at 0x280;
- the extended-connection value is in %r15b, so the edit is `xor edi,edi; inc edi` (four bytes);
- the IRK support flags are at 0x160 to 0x162 off %r15 (the same three VSCs, at table index 0xb8 to 0xba).

The APFS verify hook uses Sonoma's `VNOP_VERIFY` argument layout (22H730 has no `verifyKind`), and Lilu starts the
plugin only on Ventura. `tests/btleadv_patterns.py --target ventura`, `tests/btleadv_irk_patterns.py` and
`tests/btleadv_localkeys.py` pass against the 22H730 bluetoothd, and each pattern matches once.

## Checkers

`tools/check-my-mac.pl` treats 13.x as the `ventura` family. Its fingerprints for the MI, UMI and RSSI requests have
Ventura variants (the same layouts, built through other registers), and it counts IO80211VirtualInterface's 640 slots,
as the driver's build guard does. `tools/compat/check_compat.sh` accepts 22H730 as experimental and counts the
Ventura bluetoothd set. Against 22H730's kernel collection and bluetoothd, check-my-mac reports every check passing and
all 1214 imports of the Ventura kext present. Its output on Tahoe, Sequoia and Sonoma builds is unchanged.

## Status

Tested on the project's hackintosh (Ventura on a USB hard disk, with the iPhone 11 from [TESTED-HARDWARE](TESTED-HARDWARE.md)):

Station Wi-Fi: works.

AirDrop: the Mac and the iPhone see each other, in both directions. Sends don't work yet in either direction.
Ventura's IO80211 never marks the iPhone as a routable peer, so it doesn't post the peer to `wifip2pd`, holds the
Mac's unicast traffic and the TCP connection times out on both sides. The routability code is the same on Sonoma and
Tahoe, so something the driver passes it on Ventura differs; which input is not known yet.

Instant Hotspot: the iPhone is listed, but joining it fails. Not investigated yet.

BTLEAdvFixup: works, with no `bluetoothd` restarts. Use it instead of IntelBTPatcher on Ventura.
