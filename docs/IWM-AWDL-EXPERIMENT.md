# iwm AWDL experiment

This page is for developers and testers: how AirDrop on the older cards works, and the test logs behind it. To try it, start with the [flags in BOOT-FLAGS](BOOT-FLAGS.md#iwm-intel-8000-and-9000-series-awdl-test-flags). It ships from 0.8.0-alpha.2, off by default, in the Tahoe and Sequoia builds. The dated sections are a record of single test builds and aren't updated.

The shared listener requires DQA and one of the hardware families and firmware images under [Family-based eligibility](#family-based-eligibility). It doesn't check PCI or subsystem IDs. These are the two cards the results below come from:

| Device | PCI | Subsystem | Bundled firmware | RX path |
| --- | --- | --- | --- | --- |
| AC 9461 | `8086:9df0` | `8086:0264` | `iwm-9000-46` (`46.4e1ceb39.0`) | MQ |
| AC 8260 | `8086:24f3` | `8086:0050` | `iwm-8000C-36` (`36.ca7b901d.0`) | Legacy, family 8000 |

The matching Linux firmware family may load a different build. The radio code requires the gated iwm firmware command path and a verified Tahoe or Sequoia kernel and macOS build pair. The experimental flags are off by default.

| Boot arguments | Radio stage |
| --- | --- |
| No iwm flags | Ordinary iwm station path |
| `-itlawdliwm` | Add a native-address listener to the station's existing PHY binding and hand matching frames up to `awdl0` |
| `-itlawdliwmforce` | Implies `-itlawdliwm`; bypasses hardware-family, exact firmware-name/version, RX path/DQA and ROC feature checks for an unsafe attempt on any iwm-backed device. The iwm software queue, runtime channel/regulatory checks and macOS build verification still apply. |
| `-itlawdliwm -itlawdliwmtx` | Add a listener station and dedicated DQA TX queue for fixed-channel sync and native data |
| `-itlawdliwm -itlawdliwmroc` | On other AP channels, run a bounded receive experiment on permitted AWDL channels through the firmware's auxiliary station |
| Above, plus `-itlawdliwmrocplan` | Follow macOS's requested AWDL channel plan using bounded auxiliary-channel visits even when the AP channel could use shared-channel listening; receive-only uses the listen mask, while TX/RX is additionally gated by the firmware TX mask |
| `-itlawdliwm -itlawdliwmroc -itlawdliwmroctx` | On other AP channels, attempt native AWDL action and data transmission plus reception in short, scheduled visits |
| Above, plus `-itlawdliwmrocplan` | Retain macOS's filtered 16-slot sequence, keep the home-channel listener bound, and visit off-home entries; transmit only in slots allowed by the firmware TX mask |
| Above, plus `-itlawdliwmrocrate24` | Select 24 Mbps for unicast data; without it, the off-channel path stays at 6 Mbps |
| `-itlawdliwm -itlawdliwmrxdata` | Separately enable the promiscuous listener filter for AWDL unicast receive; risky AC 9461 firmware experiment, off by default |

The experiment waits five seconds after the association and native AWDL address are ready. The shared listener can use any currently associated channel when the firmware marks it valid, the channel is present in the host map, and neither radar nor an explicit no-adhoc restriction applies. For that existing association only, the NVM active-scan bit and the host passive-scan flag do not block the listener; other channels still require active permission. Plan mode keeps that home-channel listener bound while the auxiliary station follows eligible off-home entries from macOS's stable 16-slot plan. It filters entries through current firmware and host permissions, preserves passive entries for receive only, and gates TX separately by slot. If the plan is not ready, the driver keeps Wi-Fi and the home listener active but starts no auxiliary visit and does not fall back to a guessed channel. This tests whether AWDL can coexist with Wi-Fi staying associated on its AP channel without changing the router. The shared stages use the current station PHY. By default their TX stage uses one antenna with software-selected legacy OFDM rates, 6 Mbps for action and group traffic and 24 Mbps for unicast data. `-itlawdliwmrate54`, `-itlawdliwmht` and `-itlawdliwm2x2` raise the unicast rate, the last one with both antennas. Sync and master indications advertise a 20 MHz schedule and one stream. Sending with Block Ack and aggregation is only available with `-itlawdliwmba`, which can end in a firmware fault.

With explicit `-itlawdliwmrxdata` (or the legacy generic `-itlawdldatarx`), the listener MAC context uses the firmware's promiscuous data filter so it can receive AWDL unicast as well as multicast IPv6. The RX descriptor reports `mac_context` as a bitmask, not a context ID; the listener's ID 1 is therefore tested as bit 1. On the multi-queue RX path, frames tagged only for that listener context but carrying a non-AWDL BSSID are consumed before they can enter the normal station receive path. If the station bit is also set, the frame remains available to the normal Wi-Fi path. `ITLAWDLCoexRxListenerContext` and `ITLAWDLCoexRxListenerNonAwdlData` expose those counts; `ITLAWDLCoexDataRx` counts validated AWDL data frames. This filter is now a separate opt-in because hardware testing recorded a firmware software error while it was enabled; the evidence does not establish that the filter caused the error.

`-itlawdliwmrxsample` is an opt-in receive diagnostic. It saves the first action frame that matches the AWDL BSSID and passes the address checks, capped at 128 bytes. `ITLAWDLCoexRxActionParseNotAwdl`, `ITLAWDLCoexRxActionParseUnsupported`, and `ITLAWDLCoexRxActionParseMalformed` count parser outcomes. Non-AWDL action frames, including Block Ack ADDBA requests, now continue through the ordinary iwm receive path on the shared channel; `ITLAWDLCoexRxActionStationPass` counts those handoffs. Unsupported or malformed AWDL vendor actions remain filtered. With the sample flag, `ITLAWDLCoexRxActionSample` and its length, category, subtype, and parser-result properties expose the first sample in the I/O Registry. A non-AWDL category has subtype `255` (not applicable). The sample is not enabled by default; it can contain nearby-device AWDL metadata. The parser still accepts only validated PSF and MI frames.

The first AC 9461 transfer-stall capture was a 33-byte category-3/action-0 ADDBA request to the local AWDL address. It was previously classified as malformed AWDL and consumed before the normal Block Ack handler. The regression test now uses that captured frame. This is a specific receive-path fix; successful AirDrop transfer still requires a USB test on the target hardware.

The listener is removed before the station binding is removed. On a failed firmware-command transaction or a stalled TX queue, the experiment latches off and schedules the driver's existing Wi-Fi reinitialization. A firmware interrupt uses the existing legacy error handler. `ITLAWDLCoexStage`, `ITLAWDLCoexFaultReason`, `ITLAWDLCoexFaults`, MAC/binding results, receive handoffs, queue submissions and firmware completion counters are visible in the I/O Registry. A frame handoff or a firmware completion is evidence for that stage. A bidirectional AirDrop claim requires both transfers to complete over `awdl0` on the target card.

## USB receive test with the router on channel 40

1. Test from a copy of the working EFI on USB. Replace the USB's ForbiddenItlwm kext with the build for the laptop's macOS version, and use `-itlawdliwm -itlawdliwmroc` in that copy's boot arguments. Add `-itlawdliwmrocplan` to follow macOS's plan. For this receive test omit `-itlawdliwmtx`. Keep a rollback copy of the original EFI. Run the test indoors.
2. Leave the laptop associated with its usual Wi-Fi. Open AirDrop on a nearby Apple device before boot and keep it open while testing. The firmware gets at most 96 receive-only visits of 24 TU (about 25 ms). Receive-only plan mode selects the most-named eligible social channels; TX/RX plan mode follows off-home entries in native slot order and skips at least one slot between 76-TU windows. Passive, non-DFS entries can be listened to but never become transmit-eligible from the receive mask. Without a stable macOS plan, no auxiliary visit starts; the station association and home listener remain active.
3. Inspect counters with `ioreg -l -w0 | grep -E 'ITLAWDLCoex(HomeChannel|Roc|Faults)'`. `RocProfile` gives the firmware country and flags plus the static Intel channel flags. `RocMccMask` and `RocHostMask` show the TX channel checks; `RocListenMask` shows the separate passive receive mask. `RocPlanReady`, `RocPlanRequestedMask`, `RocPlanFirst`, and `RocPlanSecond` show plan readiness and selected channels; `RocTxPlanSlotMask` and `RocEffectivePlan` show the filtered 16-slot TX/RX plan. `RocMPDU`, `RocMPDUBad`, `RocBeacons`, and `RocActionCandidates` distinguish raw traffic from `RocObserved` validated AWDL actions and `RocForwarded` native handoffs. `RocDwellMinUS` and `RocDwellMaxUS` report matched firmware START-to-END times. A missing current channel map, no eligible channels, or an unconfirmed window stops the probe.
4. If Wi-Fi becomes unstable, boot from the normal EFI and remove `-itlawdliwmroc` from the USB configuration before retrying. This receive-only probe leaves the station PHY and binding in place.

For a named channel-6 beacon, also set `itlawdlbeacon=s<FINGERPRINT>`, where `<FINGERPRINT>` is the 16-digit hexadecimal FNV-1a-64 hash of the advertised SSID bytes. Use the receive-only flags above. Confirm the network is broadcasting on channel 6 with a second device before and during the survey. `RocTargetBeacons` counts matching beacons in confirmed visits, `RocTargetScanBeacons` counts matches during ordinary Wi-Fi scans, and `RocTargetOutsideWindow` counts other matching channel-6 descriptors. The test checks CRC, frame bounds, and the beacon elements before comparing the fingerprint. Only counts appear in the driver diagnostics. A received beacon verifies one receive path and gives a control for the later AWDL test.

## USB transmit test with the router on channel 40

For the bounded ten-minute transmit experiment, add `-itlawdliwmroctx` as well as `-itlawdliwm -itlawdliwmroc` to the USB EFI. Add `-itlawdliwmrocplan` to follow the native channel plan. The shared-PHY `-itlawdliwmtx` flag is separate. An additional `-itlawdliwmrocrate24` selects 24 Mbps for unicast data; otherwise all off-channel frames stay at the conservative 6 Mbps. Keep the rate flag off until the bounded baseline is stable. Boot with the laptop connected to its usual AP and keep the peer nearby with AirDrop open. The firmware must permit a social channel and the AP must provide a DTIM interval of at least 96 TU. The driver retains the 16 native plan entries that pass the listen policy and advertises that filtered sequence. It follows off-home entries in order; the active-channel mask decides which entries may carry TX. The station remains associated and its same-channel AWDL listener stays bound.

- The plan visits eligible off-home 64-TU slots in native order, with at least 128 TU between starts because a ROC dwell lasts 76 TU. The driver submits the command 48 TU before the advertised slot; firmware schedules START 40 TU after the command, leaving 8 TU before the 64-TU peer slot while giving the host a wider enqueue margin. A matched firmware START must cover that slot with time on each side. Both channel sequence TLVs advertise the filtered native sequence, not a compressed two-channel schedule. Scans and late firmware starts can make individual slots unavailable. The driver checks the wraparound firmware clock and the planned slot again immediately before posting each frame.
- Transmission uses the existing auxiliary station and DQA queue on one antenna. The default bounded experiment uses 6 Mbps. With `-itlawdliwmrocrate24`, AWDL action and group frames use 6 Mbps and unicast data uses 24 Mbps, matching the same-channel iwm rate policy. `ITLAWDLCoexRocTxRateMbps` reports the most recently submitted rate. The driver allows one descriptor in flight and drains it before handing the queue back to scans or changing association. A flush reply alone cannot free a DMA buffer. The existing recovery path resets the radio when a flush fails to return the descriptor. Off-channel RX accepts data from a peer whose AWDL action reached the native interface during an earlier confirmed visit on that channel.
- Off-channel unicast data uses four firmware retries with an 8 ms lifetime, checked against the AWDL slot and ROC window before submission. Other ROC frames keep a 2 ms lifetime. `ITLAWDLCoexRocTxLastRawStatus` and `RocTxLastTryCount` expose the firmware response bits and retry count alongside the decoded status.
- Keep the Apple peer off the laptop's AP if possible, with its Wi-Fi and Bluetooth radios on, to distinguish AWDL from infrastructure transfers. Send one tiny disposable file each way and verify the files arrived. Compare `netstat -n -b -I awdl0` and the I/O Registry before and after each direction. A matching TX completion alone does not prove transfer. `ITLAWDLCoexRocTxDataAcked` counts successful unicast data acknowledgments, `RocTxDone` counts completions without a proven ACK, and `RocTxMissedSlots` counts skipped slots. `RocTxLost` should remain zero. If Wi-Fi drops or a command fault occurs, use the normal EFI to recover and capture these counters before trying the experiment again.

## Shared binary validation

One Tahoe 26.7.4 (25G429) build ran on both profiles above without force.
The same executable selected legacy RX on AC 8260 and MQ RX on AC 9461.
Both laptops retained their own Bluetooth setup. Wi-Fi, Bluetooth power,
peer discovery and first-attempt 1 MiB Finder AirDrop in each direction
passed on channel 48. Both receipts matched SHA-256, with paired
`awdl0` traffic and completion records. Neither laptop lost a sampled
gateway reply during the transfers.

AC 9560 was not tested locally in this qualification. Its previously force-only firmware profile is now eligible under the normal opt-in.
tfytdyit then ran the merged build on an AC 9560 (`8086:a370`, Tahoe 26.7.4, channel 149)
without force: 158 MB from Mac to iPad at 1.24 MB/s, no firmware faults. The other direction
wasn't tested again.
Unknown profiles remain blocked by default. The existing explicit force
override bypasses these checks. No iwx hardware was tested.

## AC 8260 hardware results

One laptop on Tahoe 26.7.4 (25G429) used channel 48 at 80 MHz with
`-itlawdliwm -itlawdliwmtx -itlawdliwmawsync`. The Bluetooth setup used
BTLEAdvFixup 0.9.13 with `-btleadv -btleadvnodupfilter -btlenoscan`.
These Bluetooth flags describe the tested controller only. No force flag
was needed. The tested firmware lacks the wide channel command required by the ROC
path, so keep this profile on the associated channel.

Native AirDrop completed from AC 8260 to AC 9461 (180 MiB) and back
(1 MiB), and from AC 8260 to an M2 Mac (1 MiB) and back (16 MiB).
Receipts matched SHA-256 with completion records and `awdl0` traffic.
An earlier 180 MiB send stalled after starting. Phone discovery and
acceptance were intermittent. These results do not establish repeatability
or support for other subsystems.

## AC 9461 hardware results

On Tahoe build `25G342` with the VivoBook associated on channel 40, the off-channel TX stage saw 205 confirmed visits and 144 transmit completions. It submitted 31 data frames, received no unicast acknowledgments, and observed no peer AWDL actions or input packets on `awdl0`. The driver reported zero firmware faults during the run.

The first receive-only survey kept AirDrop open on a nearby MacBook Air. Of 96 channel-6 visits requested, 87 had matched START and END events, with measured dwells of 16–29 ms. The driver recorded zero MPDUs labeled channel 6 in confirmed visits and zero native AWDL handoffs. The MacBook Air's cached scan results had two access points on 44 and none on 6, so that run had no known channel-6 control.

A controlled beacon-counter run on 2026-12-06 used a separate `TP-LINK_F1AC2C` access point on channel 6; a nearby MacBook Air scan measured it at −35 dBm. The target remained associated on channel 40. The receive survey reported 88 `RocStarts`, seven matches during ordinary scans, zero matching beacons in confirmed off-channel windows, zero outside-window matches, zero channel-6 MPDUs, and zero firmware faults; it ended at `probe-complete`. This confirmed the SSID selector and scan path, but the driver did not report the beacon during an off-channel window. At that point, AirDrop receive and bidirectional transfer were still unverified.

The experimental and restored boots both showed high load averages within a few minutes. A CPU snapshot listed OneDrive, CloudKit, Continuity and Spotlight activity, alongside 36.9% system CPU and no idle time; that snapshot cannot rule out kernel contribution or establish a cause. Nine minutes after the restored boot, the one-minute load average had fallen to 6.75 while the five- and fifteen-minute averages were still 81.00 and 65.40. The restored system remained on channel 40 with zero firmware faults.

Intel reported world profile `00`, default source 7. The live flags for channels 6, 40, 44, and 149 were `034b`, `0761`, `0761`, and `0741`. Channels 40, 44 and 149 lacked the active-scan bit; only channel 6 passed the combined off-channel firmware and host checks. The macOS channel list reported `US`, which is a separate observation from the Intel firmware's applied profile.

In a later manual test, the user reported successful AirDrop transfers in both directions with the Mac on channel 40 and the VivoBook on channel 6; transfers completed but felt slow. The user also reported that AirDrop remained at “Waiting” with the VivoBook on channel 40. This confirms one working cross-channel setup by user observation; it does not establish support for every channel or verify the driver counters for that transfer. The current firmware map still exposes only channel 6 for off-channel use from channel 40. The fixed 512-TU rendezvous cadence remains conservative.

A later build combined unbounded ROC scheduling with 24 Mbps unicast data. The user reported Wi-Fi could not be enabled. Recovery required both removing `-itlawdliwmroccontinuous` and installing the preceding `30b22d4` kext, after which Wi-Fi returned on channel 6. Because both changes were made, this does not isolate the cause. Unbounded ROC has been removed from the implementation; the higher data rate is now a separate opt-in for a USB-only test.

On 2026-12-07, a fresh same-channel attempt with both devices on channel 40 showed “Waiting” and then failed on build `c5f8bca3`. The Mac stayed connected to Wi-Fi, but the I/O Registry showed one firmware fault (`EIO`), AWDL disabled, three completed AWDL data transmissions and zero receive frames attributed to the listener context. The current code had compared the RX descriptor's `mac_context` bitmask as a scalar ID; that has now been corrected in the local follow-up and covered by host tests. These observations do not identify the firmware fault cause or demonstrate data receive. The follow-up adds `ITLAWDLCoexFaultReason` to distinguish firmware software errors from hardware errors on a future capture. AirDrop remains unverified on this build.

The mask-diagnostic build `2fde2691` was then installed for a startup check. It reported `firmware-sw-error` before another AirDrop attempt, with one fault and AWDL disabled; Wi-Fi remained connected on channel 40, Country Code VN. The previous `e6a4ff0f` build was restored to the internal EFI and rebooted; it reported `shared-phy-tx-rx`, `TxReady=Yes`, and zero AWDL faults while Wi-Fi stayed on channel 40/VN. Promiscuous data RX is now off unless explicitly selected; AirDrop data receive remains unverified.

The follow-up candidate `b9c52f62` keeps promiscuous RX disabled unless `-itlawdliwmrxdata` is explicitly set, adds firmware-fault reason reporting, and corrects RX `mac_context` bitmask handling. The Tahoe build succeeded; the lifecycle, RX, TX lifecycle, transmit, ROC, and beacon host tests passed, and `Info.plist` lint and `git diff --check` were clean. Its binary SHA-256 is `b9c52f6256558320f0fcee746893e515d62ae5f4e20db20c9462f8264f1a286a`.

After a reboot on 2026-12-07, a read-only check found Wi-Fi on channel 48, `awdl0` up, the native AWDL interface initialized, and zero firmware faults. Tahoe was submitting synchronization-channel sequences (`len=16 enc=1 step=3`), but the iwm state stayed `shared-phy-rx`; no auxiliary ROC window started and the reported ROC channel masks were still zero. This showed the receive-only plan option was not exercising channel switching when the AP channel already qualified for shared listening. The local follow-up makes receive-only `-itlawdliwmrocplan` use bounded, plan-selected auxiliary visits in that case and wait for macOS's plan instead of falling back to a guessed channel. The Tahoe build succeeded with SHA-256 `6722f77405380c0ab5b14685c53ee0a9308692bf65ada892fcb609578dd8b639`. It was installed to the internal EFI on 2026-12-07 after backing up the previous kext and config under `Downloads/ForbiddenItlwm-AC9461/rollback-before-dynamic-plan-test-2026-12-07/`; the existing receive-only boot arguments were retained and the config passed `plutil -lint`. The VivoBook was then shut down for Linux access. After it returned on 2026-12-08, it booted Tahoe 26.7.3 (25G342) with the candidate. Read-only diagnostics showed the Wi-Fi association remained on channel 48, the native AWDL interface was up, the stable plan was ready, the requested mask was `5`, and the plan selected channels 149 and 6. The ROC path completed 88 matched START/END windows with zero firmware faults, but `RocMPDU`, action candidates, validated actions and forwarded actions were all zero; it reached `probe-complete`. This verifies schedule execution while associated but captures no AWDL frames and verifies no AirDrop transfer. The next receive capture needs a nearby AWDL peer active during the bounded probe; no router changes are needed.

On 2026-12-07, `b9c52f62` was installed to the internal EFI with `-itlawdliwmrxdata` enabled for the receive test. The kext loaded, Wi-Fi connected on channel 40 / VN, and the I/O Registry reported `RxDataPromisc=Yes`; before a transfer attempt, it latched one `firmware-sw-error` (`LastError=5`), set `Stage=firmware-fault-disabled`, and recorded zero RX frames. This shows the enabled receive-mode boot coincided with a firmware software error; it does not prove the filter caused it. No AirDrop transfer could be tested while AWDL was disabled. The failed candidate was preserved as `ForbiddenItlwm.kext-fw-fault-b9c52f62`; the original boot arguments and `e6a4ff0f` kext were restored. After reboot, the target was connected on channel 40 / VN with `Stage=shared-phy-tx-rx`, `TxReady=Yes`, and zero AWDL faults. The earlier `c5f8bca3` backup was moved from the space-limited EFI to the local Downloads backup folder. Same-channel AirDrop remains unverified.

On 2026-12-08, a nearby MacBook Air M2 attempted an AirDrop send during a fresh bounded run. The user reported the sender status changed from Waiting to Declined. The VivoBook remained associated on channel 48; the plan was ready, the run reached 96 visits with 85 matched ROC START/END events, and firmware faults remained zero. `RocMPDU`, `RocActionCandidates`, `RocObserved`, and `RocForwarded` remained zero. The transfer did not complete, and the counters do not establish who or what caused the decline.

Later on 2026-12-08, the timing-margin build `5c43c8ae` was tested with bounded plan-driven TX/RX. On channel 48, macOS's plan was ready and selected channel 6 for TX. The three-minute run ended with 91 visits, 58 matched START/END windows, 65 TX submissions and completions (52 data frames), zero ACKs, zero received MPDUs/actions/handoffs, zero lost TX buffers, and zero firmware faults; 330 TX slots were missed. The M2 showed Waiting and then Failed. The command lead was 28 TU, with firmware START expected 8 TU before the advertised slot. This confirms the driver queue completed work but does not show frames reached the peer, and AirDrop did not complete.

Review of the live macOS plan exposed a schedule mismatch: its 16 entries were `[48,0,149,0,0,149,48,48,6,0,149,0,0,149,48,48]`, while the old TX path advertised channel 6 only in slots 0 and 8 and did not keep the home-channel listener bound. The new local candidate preserves eligible native entries, filters TX and listen permission separately, keeps the home listener active during auxiliary visits, and only transmits on active-mask slots. The Tahoe kext builds at `build/iwm-awdl-ac9461-native-plan-2026-12-08/ForbiddenItlwm.kext`; its executable SHA-256 is recorded with the build output. This candidate has not yet been hardware-tested. AirDrop remains unverified in both directions.

The native-plan candidate was then installed and tested with a nearby MacBook Air M2. The sender changed from Waiting to Failed. The VivoBook stayed on channel 48 with zero firmware faults. The driver completed 16 ROC submissions (15 data frames); seven completed without a proven ACK and nine failed with last status `0x83` (`FAIL_LONG_LIMIT`). It received zero MPDUs, AWDL action candidates, or forwarded frames. `awdl0` reported 119 outbound packets and zero inbound packets; its sync builder reported `frame-built` with a 327-byte frame. The effective plan and TX mask were the expected native plan and slot 8 (`256`), at 6 Mbps. This shows the local sync/TX path ran, but the peer did not acknowledge the unicast attempts and the driver received no AWDL packets. The retry follow-up raises only off-channel unicast retries to four with an 8 ms lifetime, exposes the raw TX response and retry count, and leaves the normal Wi-Fi path unchanged. Its Tahoe build passed the link check; the executable SHA-256 is `e252ba0c8dc226053a1f8b9cb00b2ebc8c43b5e958b143219d06f4ab24fdecf3`.

The retry follow-up's test window was extended to ten minutes. Its build `9827ad9742eb3feb7e0032ecfa2f1a0142622e6849686a3f5d9aa33abbe8f2cb` was installed and loaded with Wi-Fi active on channel 48 and zero firmware faults. During a fresh M2 send, the sender changed to Failed, but the driver submitted zero frames, missed 180 planned TX slots, and received zero AWDL frames; `awdl0` showed 63 outbound and zero inbound packets. The top-level test stage was active, so this was a real scheduler miss rather than an expired test window. The four-retry change was not exercised. The full host suite passed all iwm-specific cases but remains red on 39 existing ASan reports in `awdl_reconnect_recovery.py` at `ItlIwx::iwx_newstate_task`. A follow-up widens the host command lead to 48 TU and firmware delay to 40 TU, keeping START 8 TU before the peer slot, while retaining the bounded ten-minute window and four-retry policy. The Tahoe build passed its link check; targeted ROC, lifecycle, and queue teardown tests passed. Executable SHA-256: `1306f6fa11dda01a9c0490668d90d6d1146eb3ee20ce2dff82dd22d5ba672b74`; package: `build/iwm-awdl-ac9461-unicast-retry-lead48-2026-12-08/ForbiddenItlwm-unicast-retry-lead48-2026-12-08.tgz` (SHA-256 `6480be258aa3a2a2de04248081aea8366e8d25657608f95fa8fc1ef8d74cdea2`). It was installed to the internal EFI and loaded after reboot. The first live snapshot still showed zero submissions and 111 missed slots over about 25 seconds, with zero firmware faults; the fallback plan had transmit entries only at slots 0 and 8. No new M2 send was attempted on this boot. Code review found the initial slot picker could select slot 0 even though the epoch was already 32 ms old and the command lead was 48 TU. The follow-up now starts at least two slots ahead and records a bitmask identifying which transmit gate prevented queueing (`ITLAWDLCoexRocTxGateMask`). The corrected context-diagnostic build compiled for Tahoe and passed the ASan/UBSan ROC host test plus the iwm lifecycle and TX queue lifecycle tests. Executable SHA-256: `c3e558fd7e262e87b941f12d95c7234105bacb7c184d402165e961103a1a5983`; package: `build/iwm-awdl-ac9461-gate-context-2026-12-08/ForbiddenItlwm-gate-context-2026-12-08.tgz` (SHA-256 `d7d1eb492831afe30794ad8bab522f3c840599ef2d88f6485c5e436e65445f7b`). It was installed to the verified internal EFI and loaded after reboot; boot arguments remained unchanged. During a fresh 30-second M2 send, the VivoBook stayed on channel 48 with the test stage active and zero firmware faults. Cumulative counters at the end were 85 TX submissions (77 data), 0 ACKs, 4 failed completions, 233 missed TX slots, and 0 received MPDUs, actions or forwarded frames. `awdl0` showed 79 outbound packets and zero inbound. The sampled native-plan slot was 5, which is receive-only (`TxPlanSlotMask=256`); `RocTxGateMask` was 0 at that snapshot, so it did not identify the reason for any missed eligible slot. The M2 showed Declined; no AirDrop transfer completed. The snapshot landed on receive-only slot 5, so the live `RocTxGateMask` was 0 and did not explain the missed transmit opportunity. A follow-up adds persistent `RocTxLastGateMask`, last slot/permission, START/END counts and dwell time so the last completed slot remains inspectable after the scheduler advances.

`ITLAWDLCoexRocTxGateMask` reports reasons seen during the current planned slot; it resets when a fresh slot is scheduled. `ITLAWDLCoexRocTxLastGateMask` preserves the last completed or late slot, with `RocTxLastPlanSlot`, `RocTxLastPlanSlotAllowed`, `RocTxLastWindowStarts`, `RocTxLastWindowEnds`, and `RocTxLastWindowDwellUS` for its context. `RocTxMissedSlots` aggregates late scheduling and completed TX-eligible windows that submitted no sync frame. `RocTxMissedLateSlots`, `RocTxMissedNoSyncSlots`, `RocTxMissedNoStartSlots`, `RocTxMissedNoSyncGateMask`, and their plan-slot masks split those causes; `RocTxMissedLastEarlyUS`, `RocTxMissedLastLateUS`, and `RocTxMissedMaxLateUS` measure the host timer's distance from the skipped transmit slot. `RocTxSubmittedPlanSlots`, `RocTxDataSubmittedPlanSlots`, `RocTxAckedPlanSlots`, and `RocTxFailedPlanSlots` are 16-bit masks of slots with those outcomes; `RocTxLastSubmittedPlanSlot`, `RocTxLastSubmittedChannel`, `RocTxLastSubmittedKind`, and `RocTxLastSubmittedExpectsAck` describe the last queued frame. Frame kind values are 1 action, 2 group data, and 3 unicast data. Bit values are: `0x1` disabled, `0x2` phase, `0x4` channel mismatch, `0x8` channel map, `0x10` non-TX plan slot, `0x20` home channel, `0x40` scan or other busy state, `0x80` test window closed, `0x100` slot not reached, `0x200` scan guard, `0x400` START alignment, `0x800` GP2 read, `0x1000` dwell margin, `0x2000` TX ring, `0x4000` antenna, `0x8000` frame builder, `0x10000` invalid frame, `0x20000` rate, `0x40000` enqueue, `0x80000` late schedule, and `0x100000` ROC ended without submitting its sync frame, `0x200000` listener unbound, `0x400000` native AWDL address unavailable, `0x800000` home channel mismatch, `0x1000000` AWDL address changed, and `0x2000000` ROC ended without a START event. Multiple bits can be set for one slot.

The next fresh 30-second M2 attempt on `last-slot-diag` changed from Waiting to Failed. At the final capture, the driver had submitted 26 frames (24 data) and received 26 firmware completions, but recorded zero ACKs, zero failed completions, zero lost buffers, zero RX MPDUs, zero AWDL action candidates/forwards, and zero firmware faults. The last completed ROC was receive-only slot 13 (`TxPlanSlotMask=256`, `TxLastGateMask=272`, dwell 73.6 ms); `awdl0` had 76 outbound and zero inbound IP packets. macOS had a ready plan `[48,0,149,0,0,149,48,48,6,0,149,0,0,149,48,48]`, and its AWDL peer cache still said “on, no requests yet.” The M2 showed Failed. A firmware completion is not proof of over-the-air delivery, and the run did not transfer a file.

The follow-up `rx-window-diag` adds counts for every RX descriptor observed while a ROC START/END window is active, including descriptors whose channel differs from the requested channel and the last descriptor channel/status. The Tahoe build succeeded; the ROC, receive-classification, transmit, iwm lifecycle, and TX queue lifecycle host tests passed, and `git diff --check` was clean before hardware testing. Executable SHA-256: `b4469f73479906d0227f82ff8e3352ee5aae7d20ecb183105254314d06650899`; package: `build/iwm-awdl-ac9461-rx-window-diag-2026-12-08/ForbiddenItlwm-rx-window-diag-2026-12-08.tgz` (SHA-256 `cec1eb622cf235381708af24f933b55974547f01892e71c4f84328fce70df50d`). This build was installed to the verified internal EFI and loaded after reboot. The active test boot used `-itlawdliwm -itlawdliwmroc -itlawdliwmrxsample -itlawdliwmrocplan -itlawdliwmroctx -itlawdlnativeup itlwm_cc=VN`; Wi-Fi reconnected on channel 48, country VN, and the native plan was ready with zero firmware faults. The nearby MacBook Air M2 was also on channel 48 / VN. During the fresh bounded window, the M2-to-VivoBook AirDrop send stayed at “Waiting” for over 60 seconds and was canceled. A reverse send was started from the VivoBook with the M2 selected as receiver, but no file arrived. The final cumulative counters were 78 TX submissions (70 data), 61 completions, 17 failed completions, zero ACKs, zero RX-window MPDUs, zero raw ROC MPDUs, zero AWDL action candidates/forwards, and zero firmware faults; `awdl0` showed 172 packets out and zero in. The last raw TX status was `0x83` (`FAIL_LONG_LIMIT`). A ping to the access point succeeded, so the infrastructure connection remained available. Neither direction completed an AirDrop transfer; AirDrop remains unverified on AC 9461.

A follow-up isolated the shared-channel transmitter by booting with `-itlawdliwmtx` and `-itlawdliwmrocplan`, but without `-itlawdliwmroctx`. On channel 48, the M2's AirDrop window (Everyone) found no nearby device. The target reported `TxReady=Yes`, `TxSetupResult=0`, `TxBuilt=0`, `TxSubmitted=0`, and zero firmware faults; its receive-only ROC plan completed 96 visits with no RX frames. `TxLastBuildResult=0xe00002c2` is `kIOReturnBadArgument`: `itlAWDLIwmBuildSyncProbe` currently accepts only AWDL social channels 6, 44, and 149, while this shared-channel path passed the AP's channel 48. No file transfer was attempted because the peer was not discovered. The original OpenCore config was restored byte-for-byte from a Downloads backup and validated; the target was rebooted to return to the prior off-channel test flags.

## Shared-channel channel-48 transmit and AirDrop handshake (2026-12-08)

The shared-channel builder's social-channel-only check blocked valid associated channels such as 40 and 48. The follow-up now uses the same fixed-schedule channel validation as the shared schedule builder, while leaving the off-channel ROC policy unchanged. Host bridge tests cover channels 6, 40, 48, and 149 and reject unsupported channel 52. The Tahoe build succeeded at `build/iwm-awdl-ac9461-shared-channel-2026-12-08/ForbiddenItlwm.kext`; executable SHA-256: `a55450f658f316b703448bf27e0450ae8f188c6aa6c95c1f49f18857b04e1969`. The bridge test, iwm TX/lifecycle tests, RX/ROC tests, and ASan/UBSan runs passed. The full `tools/test_awdl.py` run remains red at the existing `awdl_reconnect_recovery.py` sanitizer failure in `ItlIwx::iwx_newstate_task`.

The build was installed to the verified `disk0s1` internal EFI with a Downloads backup of the prior config and kext; the separate `disk1s1` Data volume was not touched. On the next Tahoe boot, Wi-Fi stayed associated on channel 48 / VN and `awdl0` was up. With `-itlawdliwm -itlawdliwmtx -itlawdliwmrxsample -itlawdlnativeup`, the target reported `TxReady=Yes`, `TxLastBuildResult=0`, `TxBuilt=1234`, `TxSubmitted=1234`, `TxOK=1234`, and zero firmware faults. A nearby M2 on the same channel discovered the target. During a 58-byte synthetic test send, Finder changed from Waiting to Failed, and the payload did not appear in the target's Downloads folder.

The target's `sharingd` logs show the AirDrop DISCOVER and Bonjour exchange arriving through `awdl0`; TLS connected and certificate verification succeeded, and an IDENTITY-SHARE request was received and verified. The receive handler then logged `Import identity failed` with `RPErrorDomain` code `-6756`; the later Network framework error was code `50`. No receive prompt appeared and no file transferred. This confirms that the channel-48 builder fix and enough of the AWDL/IP path to reach the receiver's AirDrop service are active, but the system stopped at identity import. The logs do not establish whether that import failure is caused by the experimental driver or the target's macOS identity state. AirDrop remains unverified on AC 9461.

A later read-only snapshot, with the same test boot still active, showed cumulative `DataRx=2108`, `DataRxHandedOff=2108`, `Forwarded=2209`, `DataRxUnknownPeer=0`, `TxBuilt=9764`, `TxSubmitted=9764`, `TxOK=9763`, and zero firmware faults on channel 48. These counters include ongoing AWDL control traffic and do not prove that an AirDrop file payload transferred.

## 16-slot ROC plan test with the MacBook Air M2 (2026-12-08)

The bounded ROC-plan build was tested with the AC 9461 Hackintosh associated on channel 48, country `VN`, and the MacBook Air M2 nearby. The M2's AirDrop window was set to Everyone and listed the Hackintosh. A send from the M2 to the Hackintosh changed from Waiting to Failed/Declined, and the test file did not appear in the Hackintosh's Downloads. The reverse send from the Hackintosh selected the M2; it stayed at Waiting and then Failed, with no receive prompt and no file in the M2's Downloads.

At the final driver snapshot, the bounded stage had ended with `RocVisits=3076`, `RocStarts=1916`, `RocEnds=1916`, `RocTxSubmitted=28` (26 data), `RocTxDone=26`, `RocTxFailed=2`, zero ACKs, zero RX-window MPDUs, zero AWDL action candidates/forwards, and zero firmware faults. The firmware/host-filtered native schedule had `RocTxPlanSlotMask=256` (slot 8 only, channel 6); the sampled final slot was 10 and TX-disallowed. The last raw TX status was `0x0201`. These counters establish that some frames were queued and the confirmed visit windows ran, but they do not establish over-the-air delivery or explain the 591 missed TX slots.

During the reverse attempt, the Hackintosh's `sharingd` resolved the M2's AirDrop service on `awdl0` port 8770 and began an IPv6 connection, but Network.framework reported a two-second connect stall. The M2 had its AirDrop Bonjour listener ready on `awdl0`; no incoming transfer prompt appeared. This places the failure before the AirDrop file-transfer stage and is consistent with the zero receive/ACK counters, but does not identify whether the remaining fault is ROC timing, firmware channel scheduling, or frame delivery. AirDrop remains unverified on this card.

After the bounded run, the internal EFI's previous boot arguments were restored from the Downloads backup and `plutil -lint` passed. Only `disk0s1` was mounted for that restore; the separate `disk1s1` Data volume was not modified. The current ROC boot configuration was also preserved in Downloads. No reboot was performed, so the loaded driver remains in its completed test state until the next restart; the restored boot arguments take effect at that restart.

The follow-up diagnostics now record separate late-schedule and no-sync miss counts, a cumulative no-sync gate mask, per-slot masks for submitted/data-submitted/acknowledged/failed frames, and the last submitted frame's channel, slot, kind, and ACK expectation. The ROC test passed under ASan/UBSan; the iwm lifecycle and TX queue lifecycle tests passed, and `git diff --check` is clean. The Tahoe build succeeded at `build/iwm-awdl-ac9461-roc-plan-diagnostics-2026-12-08/ForbiddenItlwm.kext`; executable SHA-256: `806b6e8be4b4c7102864f82984f64e806478349d50d21ed0b35d1c7b1bd178fb`. This diagnostic build has not been installed or hardware-tested. The measurements should distinguish a timer that misses the eligible slot from a ROC window that runs without submitting a sync frame, and from a frame submitted in that slot without an ACK.

## Native-clock slot alignment follow-up (2026-12-08)

Review of the failed plan-driven run found that ROC assigned a fresh per-run epoch (`sample + 32 ms`) and used it both to build synchronization frames and to number the native 16-entry plan. The macOS plan is indexed on the native uptime AWDL clock, with extended-AW boundaries at 64 TU intervals from epoch zero. Rebasing that clock can advertise a different plan slot at the instant the peer is following the original native schedule, which is a plausible cause of the zero ACK/RX result. The follow-up keeps the native epoch at zero and schedules visits from the current absolute extended-AW slot; it also exposes `RocTxPlanClockEpochUS` and tests wraparound, same-slot recurrence, and minimum lookahead. This is a timing hypothesis and has not yet been hardware-tested.

The iwm ROC timer and the native sync-frame builder both convert `clock_get_uptime()` to microseconds. The ROC sync builder uses the local epoch-zero schedule, matching `ItlAWDL::ownClock()`. ROC channel selection/command bytes, receive classification/native FCS layout, TX classification/rates, driver lifecycle, and TX queue teardown passed their focused host checks; the ROC, receive, transmit, lifecycle, and queue checks used ASan/UBSan where applicable. `git diff --check` passed. The Tahoe kext built at `build/iwm-awdl-ac9461-roc-epoch-aligned-2026-12-08/ForbiddenItlwm.kext`; executable SHA-256: `a1e53b2f89da2e3c11a3d827158287b9848095c4de6a91b06bb498c13496fb94`. Existing toolchain warnings remain (unsupported warning-option spelling, two casts in `AirportItlwmV2.cpp`, and the SDK kmodc++ deployment-target mismatch). This candidate was installed and hardware-tested as described below, but the test exposed a separate epoch-zero validation bug before it could validate the timing change.

## Epoch-zero ROC hardware run and builder fix (2026-12-08)

The epoch-aligned candidate was installed to the OpenCore EFI on `disk0s1` and booted on the AC 9461 while the station remained on channel 48 with country code `VN`. The 62-byte `AWDL-transport-probe.txt` was sent from the MacBook Air M2 to the target. Finder stayed at Waiting and then Failed; no accept prompt or received file appeared on the target. The Data volume on `disk1s1` remained mounted and was not modified.

The native plan was ready, with effective sequence `48,0,149,0,0,149,48,48,6,0,149,0,0,149,48,48` and one TX-eligible slot (slot 8/channel 6). The final snapshot showed `RocVisits=1314`, `RocStarts=898`, `RocEnds=898`, `RocTxMissedNoSyncSlots=434`, one late slot, zero TX submissions, zero RX-window MPDUs, zero ROC MPDUs/actions/forwards, zero delivered data frames, and zero firmware faults. The cumulative no-sync gate mask was `38144` (`0x9500`), which includes the frame-builder gate; it is an OR of reasons, not a per-reason frequency count.

Code review found why the timing candidate did not submit sync frames: `itlAWDLIwmBuildRocSync` rejected `epoch == 0`, and `buildAWDLSyncProbe` used the epoch value itself to decide whether the request was in ROC mode. Epoch zero is the intended native AWDL clock origin, so the wrapper returned `kIOReturnBadArgument` before the frame builder ran. This explains the build-gate evidence and means the hardware run did not test whether epoch alignment fixes over-the-air timing. The follow-up now passes ROC mode explicitly, allows epoch zero, and has a regression assertion that ROC mode remains active at epoch zero.

The corrected Tahoe build is at `build/iwm-awdl-ac9461-roc-epochzero-fix-2026-12-08/ForbiddenItlwm.kext`; executable SHA-256: `8c542d959bde6699545bf2692d056b11e923289b0e94066e62a72d7480b86c31`. The ROC, receive, transmit, iwm lifecycle, and TX teardown host checks passed with AddressSanitizer/UndefinedBehaviorSanitizer where applicable, and `git diff --check` passed. The build has the existing warning-option, cast, and SDK deployment-target warnings listed above. This corrected build was later installed and hardware-tested; AirDrop remains unverified, as recorded below.

## Shared-channel transmitter with the bounded ROC plan (2026-12-08)

The epoch-zero-corrected build was verified on the internal EFI by matching its executable SHA-256 to the local build, then booted with the existing bounded ROC flags plus `-itlawdliwmtx` to enable the station-channel transmit queue. The user-channel AWDL/ROC home channel was 48, the OpenCore country argument was `VN`, and the M2 was nearby. No router settings changed. For this boot, `disk1s1` was the EFI and `disk0s1` was the separate exFAT Data volume; only `disk1s1` was mounted to update `config.plist`, a Downloads backup was made, `plutil -lint` passed, and the Data volume was not written. The booted kext SHA-256 was `8c542d959bde6699545bf2692d056b11e923289b0e94066e62a72d7480b86c31`.

During a fresh M2 send of the uniquely named 62-byte `AWDL-transport-probe-sharedtx-20261208-2136.txt`, Finder remained at Waiting beyond 30 seconds; the file did not appear in the target's Downloads and no receive prompt appeared. An earlier send dialog displayed Sent, but the existing same-named file on the target retained its old timestamp, so it was not counted as a received file. The target's `sharingd` log showed the AWDL Bonjour/identity exchange on `awdl0`, including a verified sender record, followed by `Import identity failed` with `RPErrorDomain` code `-6756`; no public meaning for that code was established in this experiment.

The contemporaneous driver snapshot showed `TxReady=Yes`, 9,152 shared-channel TX submissions, `RocVisits=338`, `RocStarts=230`, `RocEnds=230`, and 13 raw MPDUs counted during confirmed ROC windows. `RocStage` had reached `window-unconfirmed-disabled`, `RocTxSubmitted=0`, `RocObserved=0`, `RocForwarded=0`, and `Faults=0`. These counters show the shared transmitter and portions of the ROC receive path ran without a reported firmware fault, but they do not show an AirDrop file transfer; the off-channel ROC transmitter was not active at the final capture. AirDrop remains unverified on AC 9461.

## Reverse shared-channel transfer (2026-12-08)

On the same boot and test configuration as the preceding M2-to-Hackintosh attempt, a reverse send was made from the AC 9461 Hackintosh to the MacBook Air M2. Finder reported `Sent`; a new 62-byte `AWDL-transport-probe.txt` appeared in the M2's Downloads at 21:57, and Quick Look showed the expected test-only payload. This is direct file-arrival evidence that this build can send an AirDrop file from the iwm-backed Mac to a native Mac. The earlier M2-to-Hackintosh send on this boot remained at `Waiting` and failed, with no file or receive prompt on the Hackintosh. No router settings changed.

The user separately recalls an earlier MacBook Air M2-to-VivoBook attempt, about 30 minutes before the later test, that reportedly showed `Sent` and appeared to place a file in the VivoBook's Downloads. The exact received file has not been independently identified or verified, so this remains user-reported evidence of a possible earlier receive success. It describes a separate attempt and does not change the result of the later observed attempt above.

No new I/O Registry counters or channel reading were captured during the directly observed transfer; the last verified association for that boot was channel 48 / VN. The user has since confirmed that AirDrop file transfers work normally in both directions between the MacBook Air M2 and the VivoBook. This is user-confirmed bidirectional hardware success, although the exact files, timing, and live counters for those transfers were not recorded. The earlier `Waiting` then `Failed` result remains a valid failed probe, but does not describe the current overall behavior. Keep the opt-in AWDL-unicast receive filter off by default: an earlier boot with `-itlawdliwmrxdata` coincided with a firmware software error before a transfer was attempted, though that observation does not prove the filter caused the fault. Reproduce and capture counters before changing that receive path.

## Fork-main integration build (2026-12-08)

The local AC 9461 branch was merged with fork `main` at `5271d05` (`0.7.0-beta.3`) without merge conflicts. The merged Tahoe kext built at `build/iwm-awdl-ac9461-main-publish-2026-12-08/ForbiddenItlwm.kext`; executable SHA-256: `540a2d3d77e59caa7d16b9ffb494e5a046b527dac62f0466ad7309e6b6b93f46`. The iwm AWDL receive, TX, ROC, lifecycle, and queue teardown checks passed, as did the merged queue-generation check and `git diff --check`.

The full `tools/test_awdl.py` run stopped at the Bluetooth advertising-pattern check after the executed AWDL checks passed. This host is Sequoia 15.8.3 build `24H241`, but the test runner selected its fallback Tahoe pattern set `2671`; later suite checks were not reached. The merged Tahoe build has not been installed or hardware-tested. The bidirectional AirDrop result above is from the user's previous hardware test setup.

## AC 9560 VHT80 2x2 A-MPDU — standalone and associated AirDrop (2026-12-25)

Base: `v0.8.0-alpha.2` (`320e624`). All paths are opt-in behind boot-args and
change nothing for existing users.

### Opt-in flags

- `-itlawdliwm` — iwm AWDL backend (as before).
- `-itlawdliwm2x2` — 2x2 MIMO station flags.
- `-itlawdliwmba` — TID0 Block Ack / A-MPDU aggregation.
- `-itlvht80` — VHT 80 MHz 2x2 MCS9 SGI per-frame rate.
- `-itlawdlunassoc` — standalone AWDL (bind without an associated AP).

### What this changes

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

### Measured results (real byte counters)

Measured against `awdl0` Obytes / `ITLAWDLCoexDataTx` (never the inflated
`TxAggFrames` counter).

| Scenario | Direction | Throughput | Notes |
|---|---|---|---|
| No AP, both devices offline (`-itlawdlunassoc`) | Mac -> iPad | ~16.6 MB/s | `Faults=0`, BA acked |
| Associated AP (`shared-phy-tx-rx`) | Mac -> iPad | ~15.7-17.1 MB/s | `Faults=0`, BA acked |

Previous single-frame VHT80 (no A-MPDU) topped out around 4.5 MB/s; 20 MHz
single-frame was ~2.95 MB/s. The A-MPDU path is what removes the per-frame
host-command bottleneck.

### Key diagnostics

- `ITLAWDLIwmTxAggBaAcked` — aggregate frames the peer actually Block Ack'ed
  (was 0 before the two fixes, now tracks the transfer).
- `ITLAWDLIwmTxAggQueued` — ring backpressure (was pinned at 192, now ~25-32).
- `ITLAWDLIwmBaStartSeq` / `BaSeqNext` / `DataSeqNext` — sequence-space sanity.

## References and credit

- `tfytdyit` and `retropineaple` established the shared binding, native listener address, control/management filter and monitor layout requirements on the 9560. The public issue contains the experiment write-up and a compatibility report. [Issue #37](https://github.com/retropineaple/ForbiddenItlwm/issues/37)
- `watson-a`'s GPL iwm experiment on the AC 3168 informed the listener EDCA/FIFO setup, station/queue ordering, and receive approach. The reported bidirectional transfer used a different card and firmware. [Source at 27ca659](https://github.com/watson-a/ForbiddenItlwm-3168/tree/27ca659e3d3175da31c3fba97d6382f758b3aa5b) · [AC 3168 results](https://github.com/watson-a/ForbiddenItlwm-3168/blob/27ca659e3d3175da31c3fba97d6382f758b3aa5b/docs/AC3168-AIRDROP.md)
- `Unopcoooo`'s API-46 AC 9560 branch documents transfer tests with exclusive access to the radio. This branch uses the station's existing binding for coexistence. [AC 9560 preview](https://github.com/Unopcoooo/YammyItlwm/blob/fdcb43a01671856adf6d8ea5c93611f867d17bd8/docs/awdl-status.md)
- The auxiliary visit uses the legacy AUX ROC command layout described in Intel's Linux driver and explored by Unopcoooo. The current channel map is queried with `MCC_SOURCE_GET_CURRENT`, intersected with the channel permissions already known to iwm, and cleared on firmware country updates. [Linux firmware API](https://github.com/torvalds/linux/blob/v6.1/drivers/net/wireless/intel/iwlwifi/fw/api/time-event.h) · [Linux managed station use](https://github.com/torvalds/linux/blob/v6.1/drivers/net/wireless/intel/iwlwifi/mvm/mac80211.c#L3481-L3738) · [YammyItlwm AUX command and event implementation](https://github.com/Unopcoooo/YammyItlwm/blob/fdcb43a01671856adf6d8ea5c93611f867d17bd8/itlwm/awdl/AuxRoc.hpp)
- ForbiddenItlwm's current `ItlIwx` and native AWDL bridge are the reference for receive layout, the sync builder and data queue handoff. The port keeps the existing source notices and firmware redistribution license. [Upstream base](https://github.com/retropineaple/ForbiddenItlwm/tree/8c3b07bedde53e73c0057788579cb8b87ff60b49)

## Family-based eligibility

The iwm AWDL opt-in uses the hardware family identified by
iwm_attach(), rather than an additional PCI/subsystem allowlist.

| Hardware | Firmware image | Required release | RX path |
| --- | --- | --- | --- |
| AC8260 | iwm-8000C-36 | 36.ca7b901d.0 | Legacy |
| AC8265 | iwm-8265-36 | 36.ca7b901d.0 | Legacy |
| AC9260 | iwm-9260-46 | 46.4e1ceb39.0 | MQ |
| AC9461/9462/9560 | iwm-9000-46 | 46.4e1ceb39.0 | MQ |

DQA support and consistent family/RX capabilities are required.
Unknown firmware images, releases and older hardware families
remain ineligible under the normal opt-in.

Use -itlawdliwm and -itlawdliwmtx for shared-channel TX/RX.
The force override is not required for eligible profiles.
Regulatory checks and macOS build verification remain active.

AC8260 and AC9461 have prior local hardware validation.
AC9560 has upstream experimental hardware testing.
AC8265, AC9260 and AC9462 are experimental eligibility additions,
not hardware-qualified devices.

The expanded eligibility unit tests passed on ARM64 and x86_64
with AddressSanitizer and UndefinedBehaviorSanitizer.
The x86_64 regression suite completed on macOS 26.7.5 (25G450),
with localKeys and irkList binary-pattern checks skipped in the
final run. Earlier runs passed localKeys but reproduced the
irkList pattern mismatch that existed then; 0.8.0-alpha.2 has
patterns for that build.

These results do not establish live firmware compatibility on
untested hardware or validate standalone/multi-channel operation.
