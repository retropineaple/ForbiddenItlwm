# iwm AWDL VHT80 2x2 A-MPDU, Multi-TID RX BA, and Dense-Environment Stability

Base: `v0.8.0-alpha.2` (`320e624`). All paths remain opt-in behind boot-args and
leave default behavior unchanged when disabled.

## Opt-in flags

- `-itlawdliwmfull` — one-shot preset enabling the full iwm AWDL stack below
  (still respects opt-out flags such as `-itlawdlnounassoc`, `-itlawdlnostep`,
  `-itlawdlnostbc`, `-itlawdlnoreorder`, `-itlawdlnoelect`, `-itlawdlnoumi`,
  `-itlawdlnorxba`, `-itlawdlnohwpa`, `-itlawdlnobarefill`, `-itlawdlnocoal`).
- `-itlawdliwm` — iwm AWDL backend.
- `-itlawdliwm2x2` — 2x2 MIMO station flags (`-itlawdliwm2ssadv` advertises 2SS
  capabilities in AWDL sync/MI frames).
- `-itlawdliwmba` / `-itlvht80` / `-itlv80lq` — dedicated peer STA (`sta_id 3`),
  TX Block Ack / A-MPDU aggregation, VHT 80 MHz PHY, and BA-feedback LQ rate
  stepping (`itlawdlstep=N`, `itlawdlagg=N`, `itlawdldens=N`, `-itlv80bcc`,
  `-itlawdlrts`).
- `-itlawdlbarefill` / `-itlawdlnobarefill` — completion-driven BA refill
  (enabled by default under `-itlawdliwmfull`).
- `itlawdlintcoal=N` / `-itlawdlnocoal` — RX/TX interrupt coalescing timeout
  in 32 us units (defaults to `4` = 128 us when AWDL BA/full preset is active,
  vs. hardware default `0x40` = 2048 us).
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
- `-itlawdliwmmulti` / `-itlawdliwmmulti20` — dual-PHY AWDL (`sc_phyctxt[1]` on
  a social channel `{149, 44, 6}` when associated on a non-social AP channel,
  requiring firmware `DYNAMIC_QUOTA`; mutually exclusive with `-itlawdliwmroc`;
  `-itlawdliwmmulti20` forces 20 MHz for A/B testing).
- `-itlawdliwmnooff` — opt-out for on-demand `awdl-off` parking (by default,
  dual-PHY parks `binding[1]` and suppresses idle sync frames whenever macOS
  sets `AWDL_SYNC_ENABLED=0`, waking in 0 ms on `setAWDL_SYNC_ENABLED(1)`).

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
     start BA windows at sequence 0, and recover cleanly from peer TX DELBA
     (with a 500 ms backoff before re-requesting ADDBA, and only while recent
     bulk TX is active; small control frames when idle bypass `awdlAggQueue`).
   - Completion-driven BA refill (`iwm_awdl_ba_notif()` -> `iwm_awdl_tx_pump()`,
     refilling immediately when `ring.queued` drops below watermark) plus
     shorter interrupt coalescing (`IWM_CSR_INT_COALESCING = 4` = 128 us) and
     1 ms `awdlTimer` cadence during active bulk TX / hardware-paused windows.
   - Unlock default A-MPDU aggregation limit from `32` to `63` (aligned with
     `LINK_QUAL_AGG_FRAME_LIMIT_DEF`, still capped by the peer's ADDBA
     `baPeerWindow`), and tighten `awdlAggQueue` depth cap to `128` (or
     `baPeerWindow` when `<64`) to match `hal_iwx` and reduce bufferbloat.
   - Foreign-channel Away drain & hardware pause: stop admitting new aggregate
     frames `10 ms` before an explicit foreign-channel slot (`inForeignDrain()`),
     toggle `IWM_STA_FLG_DISABLE_TX` on peer STA (`sta_id 3`) `5 ms` before
     the slot (`-itlawdlnohwpa` opts out) with `15 ms` post-Away BA grace, and
     extend foreign-channel / doze (`4 ms` AW, `18 ms` wait) gating to setup
     control traffic (`rapportd` / `oneapi.resolve`).
   - LDPC-first VHT80 LQ ladder (`AWDLIwmTxRate.hpp`) aligned with `rs.cpp`
     (2 retries per primary 2SS MCS, adding 2SS MCS7..5 SGI and 2SS MCS6..4 LGI
     steps, optional `-itlawdlrts`, 1SS STBC / antenna-alternated fallbacks,
     2-batch post-switch settle skip, gentle linear 75%..100% efficiency ramp
     across 65..80% ACK, and re-probe wrap back to `startStep` when a 1SS step
     degrades).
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
6. **Dual-PHY Non-Social AP Coexistence & On-Demand `awdl-off` Parking**
   (`-itlawdliwmmulti`, `-itlawdliwmnooff`):
   - Add `IwmAWDLPolicy.hpp` dual-PHY channel/width selection (`{149, 44, 6}`,
     auto-downgrading to 20 MHz if the 80 MHz block overlaps the station's
     80/160 MHz channel) and isolate `sc_phyctxt[1]` construction in `ctxt.cpp`
     without touching `ic_bss` or `ic_channels[]`.
   - Safe three-tier fallback: 80 MHz `PHY_CONTEXT_CMD` failure retries at
     20 MHz; persistent `phy1` failure (`phy-uncertain`) or binding rejection
     (`bind-failed`, rolling back `MAC REMOVE`) falls back to shared PHY
     without disturbing `en0`; associating on ch 149 passes straight through
     (`same-as-station`).
   - Non-social & 160 MHz fixes: `wantVht80` recognizes dual-PHY width and
     160 MHz station channels, `itlAWDLIwm80Class()` follows actual
     `Vht80Active`, dual-PHY retains the follower `selfMetric` cap, and shared-
     PHY non-social fallbacks widen Away wait (`450 ms`) and schedule PSF/MIF
     on peer-present slots.
   - On-demand `awdl-off` parking (`multiOffDecision()` with 2 s grace/data-
     activity guard): parks `binding[1]` when `itlAWDLSyncOn == 0` so `en0`
     recovers 100% airtime, suppresses idle sync frames, and triggers 0 ms
     wake/rebuild on `setAWDL_SYNC_ENABLED(1)` via `itlAWDLIwmSyncNotify()`
     once the station link is already settled.

## Measured results (real `awdl0` byte counters)

| Date & Scenario | Direction | Size | Throughput | Key diagnostics |
|---|---|---|---|---|
| 2026-12-25, no AP (`-itlawdlunassoc`) | Mac -> iPad | — | ~16.6 MB/s | `Faults=0`, TX BA acked |
| 2026-12-25, associated AP | Mac -> iPad | — | ~15.7–17.1 MB/s | `Faults=0`, TX BA acked |
| 2026-12-31, no AP, dense env (`-itlawdliwmfull`) | iPhone 17 -> Mac | 334.7 MB | **~26.2 MB/s** (~25.0 MiB/s, 12.76 s) | `Faults=0`, `RxBaSeen/Answers=10/10`, `RxBaIgnored=0`, `RxReorder=99.96%`, `ElectionPinned=2` |
| 2026-12-31, no AP, dense env (`-itlawdliwmfull`) | Mac -> iPhone 17 | 334.4 MB | **~10.0 MB/s** (~9.6 MiB/s, 33.30 s) | `Faults=0`, `TxAggBaAcked=228538/363485` (62.9%), `LqStep=6` |
| 2026-12-31, no AP, dense env (`-itlawdliwmfull`, HW pause + agg63 + rs-aligned 2SS LQ) | Mac -> iPhone 17 | 334.5 MB | **~16.7 MB/s** (~15.94 MiB/s, 20.01 s) | `Faults=0`, `TxAggBaMax=63`, `PeerTxHwPauses/Resumes=39/39` (`Err=0`), `TxDelba=2`, `LqStep=3` (68%) |
| 2026-12-31, no AP, dense env (`-itlawdliwmfull`, HW pause + agg63 + rs-aligned 2SS LQ) | iPhone 17 -> Mac | 334.4 MB | **~29.1 MB/s** (~27.72 MiB/s, 11.50 s) | `Faults=0`, `RxBaSeen/Answers=4/4`, `RxBaIgnored=0`, `RxReorderReleased=100%`, `ElectionPinned=48` |
| 2026-12-31, associated AP ch149 (`-itlawdliwmfull`, + BA refill / 128 us coal / 10 ms drain / setup gate) | Mac -> iPhone 17 | 312.8 MB | **~22.4 MB/s** (21.37 MiB/s, 14.03 s) | `Faults=0`, QUIC 0 retrans, `oneapi.resolve` 6 ms, `BaEmptyWithReady=32` (0.35%), `LqStep=1` (71%) |
| 2026-12-31, associated AP ch149 (`-itlawdliwmfull`, + BA refill / 128 us coal / 10 ms drain / setup gate) | iPhone 17 -> Mac | 319.7 MB | **~29.8 MB/s** (28.45 MiB/s, 10.46 s) | `Faults=0`, QUIC 0 retrans, RTT 18 ms |
| 2026-12-31, no AP, dense env (`-itlawdliwmfull`, + BA refill / 128 us coal / 10 ms drain / setup gate, 5 transfers) | Mac <-> iPhone 17 | 312.8 MB x5 | TX **16.3–19.6 MB/s** (15.5–18.7 MiB/s), RX **16.5–23.6 MB/s** (15.8–22.5 MiB/s) | 7/7 total transfers succeeded, `Faults=0`, `rapportd` TCP `rxmit=0`, `BaRefillFrames=422514`, `PeerTxHwPauses/Resumes=201/201` (`Err=0`) |
| 2026-12-31, associated AP ch48 160 MHz (`-itlawdliwmfull -itlawdliwmmulti`, dual-PHY ch149 VHT80 + `awdl-off` parking) | Mac <-> iPhone 17 | TX 189.5 MB, RX 43.1 MB x2 | TX **22.8 MB/s** (8.30 s), passive BLE-wake RX **15.9 MB/s** (2.60 s) & **12.2 MB/s** (3.45 s) | `Faults=0`, `MultiFallbacks=0`, `MultiWidth=80`, QUIC 0 retrans, BLE wake->QUIC 1.89 s, 4x wake/park cycles; `en0` ping drops from 40.2 ms avg / 87.5 ms max (active) to **2.41 ms avg / 7.92 ms max** (`awdl-off`, 0% loss) |

## Key diagnostics (`ioreg`)

- TX BA / LQ / HW Pause: `ITLAWDLIwmTxAggBaAcked`, `ITLAWDLIwmTxAggBaMax`,
  `ITLAWDLIwmTxAggQueued`, `ITLAWDLIwmLqLastStepStats`, `ITLAWDLIwmLqRtsEnabled`,
  `ITLAWDLIwmBaRefillEnabled`, `ITLAWDLIwmBaRefillKicks`,
  `ITLAWDLIwmBaRefillFrames`, `ITLAWDLIwmBaEmptyWithReady`,
  `ITLAWDLIwmIntCoalescing`, `ITLAWDLIwmBaTxDelbaSeen`,
  `ITLAWDLIwmBaTxDelbaRecoveries`, `ITLAWDLIwmBaPeerWindow`,
  `ITLAWDLIwmPeerTxHwPauses`, `ITLAWDLIwmPeerTxHwResumes`,
  `ITLAWDLIwmPeerTxHwPauseErrors`.
- RX BA / Reorder: `ITLAWDLIwmRxBaSeen`, `ITLAWDLIwmRxBaAnswers`,
  `ITLAWDLIwmRxBaIgnored`, `ITLAWDLIwmRxBaTidMask`,
  `ITLAWDLIwmRxReorderDirect`, `ITLAWDLIwmRxReorderBuffered`,
  `ITLAWDLIwmRxReorderReleased`.
- Election / Sync / Peer STA: `ITLAWDLIwmElectionPinned`,
  `ITLAWDLIwmElectionChanges`, `ITLAWDLIwmElectionMacOSUsed`,
  `ITLAWDLIwmPeerStaSwitches`, `ITLAWDLIwmAwSyncLastDataPeer`.
- Dual-PHY / On-Demand Off: `ITLAWDLCoexMultiEnabled`,
  `ITLAWDLCoexMultiActive`, `ITLAWDLCoexMultiWidth`, `ITLAWDLCoexMultiState`,
  `ITLAWDLCoexMultiPhyResult`, `ITLAWDLCoexMultiAdds`,
  `ITLAWDLCoexMultiFallbacks`, `ITLAWDLAPCapDynQuota`, `ITLAWDLIwmHonorOff`,
  `ITLAWDLIwmSyncOn`, `ITLAWDLIwmOffSyncSkips`, `ITLAWDLIwmOffRemoves`,
  `ITLAWDLIwmOffWakes`.
