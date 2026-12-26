# iwm AWDL VHT80 2x2 A-MPDU — standalone & associated AirDrop (opt-in)

Base: `v0.8.0-alpha.2` (`320e624`). All paths are opt-in behind boot-args and
change nothing for existing users.

## Opt-in flags

- `-itlawdliwm` — iwm AWDL backend (as before).
- `-itlawdliwm2x2` — 2x2 MIMO station flags.
- `-itlawdliwmba` — TID0 Block Ack / A-MPDU aggregation.
- `-itlvht80` — VHT 80 MHz 2x2 MCS9 SGI per-frame rate.
- `-itlawdlunassoc` — standalone AWDL (bind without an associated AP).

## What this changes

1. **Standalone AWDL** (`-itlawdlunassoc`): keep the listener bound continuously
   and hold all non-join scans, so AirDrop works with no AP association at all.
2. **Standalone VHT80 PHY**: describe the 80 MHz block (primary 149, center 5775)
   before the PHY-context update, and compute `ctrl_pos` from the channel being
   configured instead of `ic_bss->ni_chan` (which still points at the old channel
   during the update).
3. **Dedicated peer station + TID0 aggregate queue** (port of LLuptak's NekoDrop
   PR #729 architecture): `sta_id 3`, queue 10, TID0, LQ bound to the peer
   station. The monitor station / queue 17 stays for AWDL action and group frames.
4. **BA notification handling in standalone mode**: `iwm_rx_tx_ba_notif()` used to
   return early on `ic_state != IEEE80211_S_RUN`. Standalone mode never reaches
   `S_RUN`, so every BA notification was dropped, aggregates were never reclaimed
   and the 192-slot ring stalled. The AWDL peer-station BA path now runs before
   that state gate.
5. **ADDBA starting sequence**: start the TID0 BA window at sequence 0 instead of
   the `awdlDataSeq` snapshot taken when the request was built. While the
   handshake was in flight, non-QoS frames advanced `awdlDataSeq` past the peer's
   64-frame BA window, so every aggregate was out-of-window and `txed_2_done`
   stayed 0.

## Measured results (real byte counters)

Measured against `awdl0` Obytes / `ITLAWDLCoexDataTx` (never the inflated
`TxAggFrames` counter).

| Scenario | Direction | Throughput | Notes |
|---|---|---|---|
| No AP, both devices offline (`-itlawdlunassoc`) | Mac -> iPad | ~16.6 MB/s | `Faults=0`, BA acked |
| Associated AP (`shared-phy-tx-rx`) | Mac -> iPad | ~15.7-17.1 MB/s | `Faults=0`, BA acked |

Previous single-frame VHT80 (no A-MPDU) topped out around 4.5 MB/s; 20 MHz
single-frame was ~2.95 MB/s. The A-MPDU path is what removes the per-frame
host-command bottleneck.

## Key diagnostics

- `ITLAWDLIwmTxAggBaAcked` — aggregate frames the peer actually Block Ack'ed
  (was 0 before the two fixes, now tracks the transfer).
- `ITLAWDLIwmTxAggQueued` — ring backpressure (was pinned at 192, now ~25-32).
- `ITLAWDLIwmBaStartSeq` / `BaSeqNext` / `DataSeqNext` — sequence-space sanity.
