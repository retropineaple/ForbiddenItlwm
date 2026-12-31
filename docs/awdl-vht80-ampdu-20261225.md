# iwm AWDL VHT80 2x2 A-MPDU, Multi-TID RX BA, and Dense-Environment Stability

Base: `v0.8.0-alpha.2` (`320e624`). All paths remain opt-in behind boot-args and
leave default behavior unchanged when disabled.

## Opt-in flags

- `-itlawdliwmfull` — one-shot preset enabling the full iwm AWDL stack below
  (still respects opt-out flags such as `-itlawdlnounassoc`, `-itlawdlnostep`,
  `-itlawdlnostbc`, `-itlawdlnoreorder`, `-itlawdlnoelect`, `-itlawdlnoumi`,
  `-itlawdlnorxba`, `-itlawdlnohwpa`).
- `-itlawdliwm` — iwm AWDL backend.
- `-itlawdliwm2x2` — 2x2 MIMO station flags (`-itlawdliwm2ssadv` advertises 2SS
  capabilities in AWDL sync/MI frames).
- `-itlawdliwmba` / `-itlvht80` / `-itlv80lq` — dedicated peer STA (`sta_id 3`),
  TX Block Ack / A-MPDU aggregation, VHT 80 MHz PHY, and BA-feedback LQ rate
  stepping (`itlawdlstep=N`, `itlawdlagg=N`, `itlawdldens=N`, `-itlv80bcc`).
- `-itlawdlrxba` — multi-TID receive Block Ack (up to 4 concurrent TID slots)
  with host-side RX reorder buffer.
- `-itlawdlunassoc` — standalone AWDL without AP association (aligned with
  iwx PR #186 scan/park model).
- `-itlawdliwmawsync` / `-itlawdlresync` / `-itlawdltx64` — peer AW schedule
  gating, AP <-> standalone resync & peer-STA protection, 64-frame TX bursts.
- `-itlawdliwmvo` / `-itlwaggvo` / `itlwtxop=N` — VO AC / FIFO placement and
  EDCA TXOP tuning.
- `-itlawdlelect` / `-itlawdlumi` — iwm AWDL election, clock sync, and unicast
  Master Indication delivery.

## What this changes

1. **Standalone AWDL & VHT80 PHY** (`-itlawdlunassoc`, `-itlvht80`):
   - Park idle `S_SCAN` loops via `ic_awdl_unassoc_idle_scan` instead of
     synthetic `ScanDone` holds; real WCL scans and joins still tear down the
     listener cleanly.
   - Configure the 80 MHz PHY context (primary 149, center 5775) and compute
     `ctrl_pos` from the target channel rather than `ic_bss->ni_chan`.
   - Drop non-AWDL management/control frames from the listener context so
     neighbor frames cannot corrupt station RSSI or sequence tracking.
2. **Dedicated Peer STA, TX A-MPDU, Hardware Away Pause & BA-Driven LQ Stepper**:
   - Port of LLuptak's NekoDrop PR #729 architecture (`sta_id 3`, aggregate
     queue, LQ table bound to peer STA; monitor STA/queue kept for action and
     group frames).
   - Process AWDL peer-station BA notifications before `ic_state != S_RUN`,
     start BA windows at sequence 0, and recover cleanly from peer TX DELBA.
   - Unlock default A-MPDU aggregation limit from `32` to `63` (aligned with
     `LINK_QUAL_AGG_FRAME_LIMIT_DEF`, still capped by the peer's ADDBA
     `baPeerWindow`), and tighten `awdlAggQueue` depth cap to `128` (or
     `baPeerWindow` when `<64`) to match `hal_iwx` and reduce bufferbloat.
   - Toggle `IWM_STA_FLG_DISABLE_TX` on peer STA (`sta_id 3`) during explicit
     foreign-channel Away windows (`-itlawdlnohwpa` opts out) with `15 ms`
     post-Away BA grace so queued A-MPDUs stop firing into an absent peer.
   - LDPC-first VHT80 LQ ladder (`AWDLIwmTxRate.hpp`) aligned with `rs.cpp`
     (2 retries per primary 2SS MCS, adding 2SS MCS7..5 SGI and 2SS MCS6..4 LGI
     steps, 1SS STBC / antenna-alternated fallbacks, and re-probe wrap back to
     `startStep` when a 1SS step degrades).
3. **Peer-STA Bulk Protection & Multi-TID RX Block Ack**:
   - `iwm_aw_sync_pin_peer()` protects an active bulk transfer peer (`>=500 B`
     frames within 2 s) from preemption by neighbor probes or ADDBA requests,
     allows sustained bulk traffic (4 big frames) to take over a quiet/small-
     frame STA, and self-heals `awdlAwSyncAddr` drift.
   - `awdlRxBaSlots[4]` supports up to 4 concurrent RX BA TIDs per peer STA
     with per-slot host reorder buffers (`AWDLIwmRxReorder.hpp`), routing QoS
     data, BAR, `IWM_BAR_FRAME_RELEASE`, `IWM_FRAME_RELEASE`, and per-TID DELBA
     without tearing down sibling TIDs.
4. **Dense-Environment Election Capacity & Pinned-Peer Tree Affinity**:
   - Expand `AWDLElection` peer table from `8` to `48` with stale-first
     eviction so high-density rooms (30+ Apple devices) do not evict
     `choice.parent` or the active transfer peer.
   - Add `Election::runPinnedPeer()` so `iwm_awdl_election_run()` follows the
     active bulk transfer peer's sync tree and clock when fresh and loop-free.
   - Cap standalone advertised `selfMetric` so single-channel iwm remains a
     follower instead of hijacking Master and stalling Slot 8..15 RX.
5. **AWDL Bridge, Data Activity & UMI Integration**:
   - Wire iwm providers for AW start/end, data counters/peers
     (`AWDLIwmDataActivity.hpp`), clock/election state, and unicast MI into
     `AirportItlwmV2.cpp`.

## Measured results (real `awdl0` byte counters)

| Date & Scenario | Direction | Size | Throughput | Key diagnostics |
|---|---|---|---|---|
| 2026-12-25, no AP (`-itlawdlunassoc`) | Mac -> iPad | — | ~16.6 MB/s | `Faults=0`, TX BA acked |
| 2026-12-25, associated AP | Mac -> iPad | — | ~15.7–17.1 MB/s | `Faults=0`, TX BA acked |
| 2026-12-31, no AP, dense env (`-itlawdliwmfull`) | iPhone 17 -> Mac | 334.7 MB | **~26.2 MB/s** (~25.0 MiB/s, 12.76 s) | `Faults=0`, `RxBaSeen/Answers=10/10`, `RxBaIgnored=0`, `RxReorder=99.96%`, `ElectionPinned=2` |
| 2026-12-31, no AP, dense env (`-itlawdliwmfull`) | Mac -> iPhone 17 | 334.4 MB | **~10.0 MB/s** (~9.6 MiB/s, 33.30 s) | `Faults=0`, `TxAggBaAcked=228538/363485` (62.9%), `LqStep=6` |
| 2026-12-31, no AP, dense env (`-itlawdliwmfull`, HW pause + agg63 + rs-aligned 2SS LQ) | Mac -> iPhone 17 | 334.5 MB | **~16.7 MB/s** (~15.94 MiB/s, 20.01 s) | `Faults=0`, `TxAggBaMax=63`, `PeerTxHwPauses/Resumes=39/39` (`Err=0`), `TxDelba=2`, `LqStep=3` (68%) |
| 2026-12-31, no AP, dense env (`-itlawdliwmfull`, HW pause + agg63 + rs-aligned 2SS LQ) | iPhone 17 -> Mac | 334.4 MB | **~29.1 MB/s** (~27.72 MiB/s, 11.50 s) | `Faults=0`, `RxBaSeen/Answers=4/4`, `RxBaIgnored=0`, `RxReorderReleased=100%`, `ElectionPinned=48` |

## Key diagnostics (`ioreg`)

- TX BA / LQ / HW Pause: `ITLAWDLIwmTxAggBaAcked`, `ITLAWDLIwmTxAggBaMax`,
  `ITLAWDLIwmTxAggQueued`, `ITLAWDLIwmLqLastStepStats`,
  `ITLAWDLIwmBaTxDelbaSeen`, `ITLAWDLIwmBaTxDelbaRecoveries`,
  `ITLAWDLIwmBaPeerWindow`, `ITLAWDLIwmPeerTxHwPauses`,
  `ITLAWDLIwmPeerTxHwResumes`, `ITLAWDLIwmPeerTxHwPauseErrors`.
- RX BA / Reorder: `ITLAWDLIwmRxBaSeen`, `ITLAWDLIwmRxBaAnswers`,
  `ITLAWDLIwmRxBaIgnored`, `ITLAWDLIwmRxBaTidMask`,
  `ITLAWDLIwmRxReorderDirect`, `ITLAWDLIwmRxReorderBuffered`,
  `ITLAWDLIwmRxReorderReleased`.
- Election / Sync / Peer STA: `ITLAWDLIwmElectionPinned`,
  `ITLAWDLIwmElectionChanges`, `ITLAWDLIwmElectionMacOSUsed`,
  `ITLAWDLIwmPeerStaSwitches`, `ITLAWDLIwmAwSyncLastDataPeer`.
