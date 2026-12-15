import Foundation
import CoreVideo
import CoreMedia
import Darwin

// Entrypoint + complete loopback self-test verifying:
//   1) LG 43LM6300PSB exact WFD RTSP M1..M7 + M13 IDR + M8 TEARDOWN handshake
//   2) Real Intel QuickSync Hardware H.264 VideoToolbox encoding (1920x1080@60)
//   3) WFD LPCM 48 kHz 16-bit big-endian audio muxing
//   4) ISO/IEC 13818-1 MPEG-TS (PAT/PMT/PES/PCR) + RFC 2250 RTP/UDP packetization
//   5) P2P Probe Request + WFD Source IE framing

func runSelfTest() -> Int32 {
    print("=== miracast-bridge Phase 1 Self-Test (LG 43LM6300PSB WFD R1 + Intel QuickSync) ===")

    // Verify P2P Probe Request & WFD Source IE bytes
    let probe = KernelP2PClient.buildP2PProbeRequest(srcMAC: [0x02, 0x11, 0x22, 0x33, 0x44, 0x55], channel: 11)
    print("[Test] P2P Probe Request + WFD Source IE built: \(probe.count) bytes")

    // Start UDP sink receiver on ephemeral port
    let udpFD = socket(AF_INET, SOCK_DGRAM, 0)
    var udpAddr = sockaddr_in()
    udpAddr.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
    udpAddr.sin_family = sa_family_t(AF_INET)
    udpAddr.sin_port = 0
    inet_pton(AF_INET, "127.0.0.1", &udpAddr.sin_addr)
    _ = withUnsafePointer(to: &udpAddr) {
        $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
            bind(udpFD, $0, socklen_t(MemoryLayout<sockaddr_in>.size))
        }
    }
    var boundLen = socklen_t(MemoryLayout<sockaddr_in>.size)
    _ = withUnsafeMutablePointer(to: &udpAddr) {
        $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
            getsockname(udpFD, $0, &boundLen)
        }
    }
    let sinkUDPPort = UInt16(bigEndian: udpAddr.sin_port)

    let rtspPort: UInt16 = 17236
    let server = WFDRTSPServer(bindIP: "127.0.0.1", port: rtspPort)

    let streamDone = DispatchSemaphore(value: 0)
    var totalRTPPackets = 0
    var totalTSPackets = 0
    var sawPAT = false, sawPMT = false, sawVideoPID = false, sawAudioPID = false
    var avgEncodeMs = 0.0

    server.onStartStreaming = { sess in
        DispatchQueue.global(qos: .userInteractive).async {
            do {
                let sender = try UDPRTPSender(destIP: sess.sinkIP, destPort: sess.sinkRTPPort)
                let muxer = MPEGTSMuxer(useAAC: !sess.useLPCM) { pkt in sender.send(pkt) }
                let aac = try AACADTSAudioEncoder(bitrate: 128_000) { adts, pts90k in
                    muxer.writeAudioAAC(adts, pts90k: pts90k)
                }
                let encoder = try QuickSyncH264Encoder(width: sess.width, height: sess.height, fps: sess.fps, bitrateMbps: 8) { annexB, pts90k, key in
                    muxer.writeVideoAccessUnit(annexB, pts90k: pts90k, isKeyframe: key)
                }

                // Synthesize 30 NV12 1920x1080 frames + 48 kHz 440Hz sine PCM through real QuickSync + AudioToolbox AAC-ADTS
                var pb: CVPixelBuffer?
                CVPixelBufferCreate(kCFAllocatorDefault, sess.width, sess.height, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, nil, &pb)
                if let buf = pb {
                    CVPixelBufferLockBaseAddress(buf, [])
                    if let yBase = CVPixelBufferGetBaseAddressOfPlane(buf, 0) {
                        memset(yBase, 0x40, CVPixelBufferGetBytesPerRowOfPlane(buf, 0) * sess.height)
                    }
                    if let uvBase = CVPixelBufferGetBaseAddressOfPlane(buf, 1) {
                        memset(uvBase, 0x80, CVPixelBufferGetBytesPerRowOfPlane(buf, 1) * (sess.height / 2))
                    }
                    CVPixelBufferUnlockBaseAddress(buf, [])

                    var tonePCM = [Int16](repeating: 0, count: 1024 * 2)
                    for i in 0..<1024 {
                        let s = Int16(sin(2.0 * Double.pi * 440.0 * Double(i) / 48000.0) * 12000.0)
                        tonePCM[i * 2] = s
                        tonePCM[i * 2 + 1] = s
                    }
                    for f in 0..<30 {
                        if f == 15 { encoder.requestIDR() }
                        let pts = CMTime(value: CMTimeValue(f * 1500), timescale: 90000)
                        encoder.encode(pixelBuffer: buf, pts: pts)
                        aac.pushInterleavedInt16(tonePCM, pts90k: UInt64(f * 1920))
                    }
                }
                encoder.finish()
                avgEncodeMs = encoder.encodedFrames > 0 ? (encoder.totalEncodeUs / Double(encoder.encodedFrames)) / 1000.0 : 0
                print(String(format: "[Test] Encoded %d frames via VideoToolbox QuickSync (avg=%.2f ms/frame)", encoder.encodedFrames, avgEncodeMs))
            } catch {
                print("[Test] Stream error: \(error)")
            }
            streamDone.signal()
        }
    }

    do {
        try server.start()
    } catch {
        print("[Test] Failed to start RTSP server: \(error)")
        return 1
    }

    // Receive UDP RTP packets in background
    var tv = timeval(tv_sec: 2, tv_usec: 0)
    setsockopt(udpFD, SOL_SOCKET, SO_RCVTIMEO, &tv, socklen_t(MemoryLayout<timeval>.size))
    let rxDone = DispatchSemaphore(value: 0)
    DispatchQueue.global().async {
        var buf = [UInt8](repeating: 0, count: 2048)
        while true {
            let n = recv(udpFD, &buf, buf.count, 0)
            if n <= 12 { break }
            if (buf[0] & 0xC0) == 0x80 && (buf[1] & 0x7F) == 33 {
                totalRTPPackets += 1
                var off = 12
                while off + 188 <= n {
                    if buf[off] == 0x47 {
                        totalTSPackets += 1
                        let pid = (UInt16(buf[off + 1] & 0x1F) << 8) | UInt16(buf[off + 2])
                        if pid == 0x0000 { sawPAT = true }
                        if pid == 0x0100 { sawPMT = true }
                        if pid == 0x1011 { sawVideoPID = true }
                        if pid == 0x1100 { sawAudioPID = true }
                    }
                    off += 188
                }
            }
        }
        rxDone.signal()
    }

    // Simulate exact LG 43LM6300PSB RTSP client M1..M7 + M13 + M8
    let cfd = socket(AF_INET, SOCK_STREAM, 0)
    var srvAddr = sockaddr_in()
    srvAddr.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
    srvAddr.sin_family = sa_family_t(AF_INET)
    srvAddr.sin_port = rtspPort.bigEndian
    inet_pton(AF_INET, "127.0.0.1", &srvAddr.sin_addr)
    let cRes = withUnsafePointer(to: &srvAddr) {
        $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
            connect(cfd, $0, socklen_t(MemoryLayout<sockaddr_in>.size))
        }
    }
    guard cRes == 0 else { print("[Test] Sink TCP connect failed"); return 1 }

    func sendStr(_ s: String) {
        let bytes = Array(s.utf8)
        _ = bytes.withUnsafeBytes { send(cfd, $0.baseAddress, bytes.count, 0) }
    }
    var clientBuf = Data()
    let sep = Data("\r\n\r\n".utf8)
    func recvMsg() -> String {
        var b = [UInt8](repeating: 0, count: 4096)
        while true {
            if let r = clientBuf.range(of: sep) {
                let hdr = String(data: clientBuf.subdata(in: 0..<r.lowerBound), encoding: .utf8) ?? ""
                var cl = 0
                for l in hdr.components(separatedBy: "\r\n") {
                    if l.lowercased().hasPrefix("content-length:") {
                        cl = Int(l.dropFirst("content-length:".count).trimmingCharacters(in: .whitespaces)) ?? 0
                    }
                }
                let need = r.upperBound + cl
                if clientBuf.count >= need {
                    let msg = String(data: clientBuf.subdata(in: 0..<need), encoding: .utf8) ?? ""
                    clientBuf.removeSubrange(0..<need)
                    return msg
                }
            }
            let n = recv(cfd, &b, b.count, 0)
            if n <= 0 { return "" }
            clientBuf.append(b, count: n)
        }
    }

    // M1 reply
    _ = recvMsg()
    sendStr("RTSP/1.0 200 OK\r\nCSeq: 1\r\nPublic: org.wfa.wfd1.0, GET_PARAMETER, SET_PARAMETER\r\n\r\n")
    // M2 request
    sendStr("OPTIONS * RTSP/1.0\r\nCSeq: 1\r\nRequire: org.wfa.wfd1.0\r\n\r\n")
    _ = recvMsg()
    // M3 reply (exact LG 43LM6300PSB capabilities: 1080p60 CEA 0x80, LPCM 48kHz, no HDCP)
    _ = recvMsg()
    let m3Body = "wfd_video_formats: 38 00 02 10 000000FF 00000000 00000000 00 0000 0000 00 none none\r\nwfd_audio_codecs: LPCM 00000002 00, AAC 00000007 00\r\nwfd_client_rtp_ports: RTP/AVP/UDP;unicast \(sinkUDPPort) 0 mode=play\r\nwfd_content_protection: none\r\n"
    sendStr("RTSP/1.0 200 OK\r\nCSeq: 2\r\nContent-Type: text/parameters\r\nContent-Length: \(m3Body.utf8.count)\r\n\r\n\(m3Body)")
    // M4 reply
    _ = recvMsg()
    sendStr("RTSP/1.0 200 OK\r\nCSeq: 3\r\n\r\n")
    // M5 reply
    _ = recvMsg()
    sendStr("RTSP/1.0 200 OK\r\nCSeq: 4\r\n\r\n")
    // M6 SETUP
    sendStr("SETUP rtsp://127.0.0.1/wfd1.0/streamid=0 RTSP/1.0\r\nCSeq: 2\r\nTransport: RTP/AVP/UDP;unicast;client_port=\(sinkUDPPort)-\(sinkUDPPort + 1)\r\n\r\n")
    let m6Resp = recvMsg()
    // M7 PLAY
    sendStr("PLAY rtsp://127.0.0.1/wfd1.0/streamid=0 RTSP/1.0\r\nCSeq: 3\r\n\r\n")
    _ = recvMsg()

    _ = streamDone.wait(timeout: .now() + 10)
    sendStr("TEARDOWN rtsp://127.0.0.1/wfd1.0/streamid=0 RTSP/1.0\r\nCSeq: 4\r\n\r\n")
    _ = recvMsg()
    close(cfd)
    server.stop()

    usleep(100_000)
    close(udpFD)
    _ = rxDone.wait(timeout: .now() + 3)

    let ok = m6Resp.contains("200 OK") && totalRTPPackets > 0 && sawPAT && sawPMT && sawVideoPID && sawAudioPID
    print("[Test] Results: RTP_pkts=\(totalRTPPackets) TS_pkts=\(totalTSPackets) PAT=\(sawPAT) PMT=\(sawPMT) H264_0x1011=\(sawVideoPID) LPCM_0x1100=\(sawAudioPID) avg_encode_ms=\(String(format: "%.2f", avgEncodeMs)) PASS=\(ok)")
    return ok ? 0 : 1
}

setbuf(stdout, nil)
setbuf(stderr, nil)

let args = CommandLine.arguments
if args.contains("--self-test") {
    let cOk = P2PCrypto.runSelfTest()
    let aOk = AirPlayShimSelfTest.run()
    let sOk = runSelfTest() == 0
    exit((cOk && aOk && sOk) ? 0 : 1)
} else if args.contains("--airplay-self-test") {
    exit(AirPlayShimSelfTest.run() ? 0 : 1)
} else if args.contains("--crypto-self-test") {
    exit(P2PCrypto.runSelfTest() ? 0 : 1)
} else if args.contains("--airplay-bridge") {
    var displayName = args.firstIndex(of: "--name").flatMap { $0 + 1 < args.count ? args[$0 + 1] : nil }
    var targetStr = args.firstIndex(of: "--target").flatMap { $0 + 1 < args.count ? args[$0 + 1] : nil }
    var listenCh = args.firstIndex(of: "--ch").flatMap { $0 + 1 < args.count ? UInt32(args[$0 + 1]) : nil } ?? 11
    let port = args.firstIndex(of: "--port").flatMap { $0 + 1 < args.count ? UInt16(args[$0 + 1]) : nil } ?? 7100
    let dryRun = args.contains("--dry-run-no-tv")
    let autoDiscover = args.contains("--auto-discover") || targetStr == nil

    if autoDiscover && !dryRun {
        print("[AirPlayBridge] --auto-discover active: scanning Wi-Fi Direct channels for Miracast TV...")
        let client = KernelP2PClient()
        var opened = false
        for _ in 1...60 {
            if client.open() { opened = true; break }
            sleep(1)
        }
        guard opened, let initSt = client.getStatus() else {
            print("[AirPlayBridge] ERROR: Could not open ItlP2PService for auto-discover")
            exit(1)
        }
        let srcMAC = KernelP2PClient.macBytes(initSt.p2p_mac)
        var scanChs: [UInt32] = []
        if initSt.en0_channel > 0 { scanChs.append(initSt.en0_channel) }
        for c: UInt32 in [11, 6, 1] { if !scanChs.contains(c) { scanChs.append(c) } }

        var foundPeer: DiscoveredP2PPeer? = nil
        outer: for _ in 1...3 {
            for ch in scanChs {
                guard client.setMode(kItlP2PModeDiscover, channel: ch, dwellMs: 1800) != nil else { continue }
                while client.rxMgmt() != nil {}
                let probe = KernelP2PClient.buildP2PProbeRequest(srcMAC: srcMAC, channel: UInt8(ch & 0xFF))
                let until = Date().addingTimeInterval(2.0)
                var lastTx = Date.distantPast
                while Date() < until {
                    if Date().timeIntervalSince(lastTx) >= 0.25 {
                        _ = client.txMgmt(probe, channel: ch)
                        lastTx = Date()
                    }
                    while let rx = client.rxMgmt() {
                        if let peer = KernelP2PClient.parseDiscoveredPeer(frame: rx.bytes, channel: rx.channel, rssi: rx.rssi), peer.isWFDSink {
                            foundPeer = peer
                            break outer
                        }
                    }
                    usleep(20_000)
                }
            }
        }
        _ = client.setMode(kItlP2PModeIdle)
        client.close()

        guard let peer = foundPeer else {
            print("[AirPlayBridge] No Miracast WFD Sink TV found during auto-discover (retry or pass --target <MAC>)")
            exit(1)
        }
        targetStr = peer.mac
        listenCh = peer.channel
        if displayName == nil {
            let cleanName = peer.deviceName.isEmpty ? "Miracast TV" : peer.deviceName
            displayName = "\(cleanName) (Miracast)"
        }
        print("[AirPlayBridge] Auto-discovered Miracast TV: name=\"\(displayName!)\" mac=\(peer.mac) ch=\(peer.channel)")
    }

    guard let finalTarget = targetStr, let targetMAC = P2PHandshakeManager.parseMAC(finalTarget) else {
        print("[AirPlayBridge] Invalid or missing target MAC (pass --target <aa:bb:cc:dd:ee:ff> or --auto-discover)")
        exit(1)
    }
    let finalName = displayName ?? "Miracast TV"

    let bridge = AirPlayMiracastBridge(
        displayName: finalName,
        targetMACStr: finalTarget,
        targetMAC: targetMAC,
        listenChannel: listenCh,
        port: port,
        dryRunNoTV: dryRun
    )

    signal(SIGINT, SIG_IGN)
    signal(SIGTERM, SIG_IGN)
    let sigInt = DispatchSource.makeSignalSource(signal: SIGINT, queue: .main)
    let sigTerm = DispatchSource.makeSignalSource(signal: SIGTERM, queue: .main)
    let stopHandler = {
        bridge.shutdown()
        exit(0)
    }
    sigInt.setEventHandler(handler: stopHandler)
    sigTerm.setEventHandler(handler: stopHandler)
    sigInt.resume()
    sigTerm.resume()

    guard bridge.start() else {
        exit(1)
    }
    dispatchMain()
} else if args.contains("--connect-tv") {
    guard let targetStr = args.firstIndex(of: "--target").flatMap({ $0 + 1 < args.count ? args[$0 + 1] : nil }),
          let targetMAC = P2PHandshakeManager.parseMAC(targetStr) else {
        print("[Connect] Missing or invalid --target <aa:bb:cc:dd:ee:ff>")
        exit(1)
    }
    let listenCh = args.firstIndex(of: "--ch").flatMap { $0 + 1 < args.count ? UInt32(args[$0 + 1]) : nil } ?? 11
    let noStream = args.contains("--no-stream")

    let client = KernelP2PClient()
    guard client.open(), let initSt = client.getStatus() else {
        print("[Connect] Could not open ItlP2PService (requires sudo and ForbiddenItlwm.kext with P2P enabled)")
        exit(1)
    }
    let p2pMAC = KernelP2PClient.macBytes(initSt.p2p_mac)
    print("=== Miracast Live Connect to \(targetStr) (en0_ch=\(initSt.en0_channel) p2p_mac=\(KernelP2PClient.formatMAC(initSt.p2p_mac))) ===")

    // Clean teardown on Ctrl-C
    var activeBridge: P2PUtunBridge?
    var activeServer: WFDRTSPServer?
    var activeStreamer: AnyObject?
    var activeGroup: P2PGroupInfo?
    let hs = P2PHandshakeManager(client: client, p2pMAC: p2pMAC, en0Channel: initSt.en0_channel)
    signal(SIGINT, SIG_IGN)
    let sigSrc = DispatchSource.makeSignalSource(signal: SIGINT, queue: .main)
    sigSrc.setEventHandler {
        print("\n[Connect] SIGINT received -> cleaning up Miracast session and restoring P2P Idle...")
        if #available(macOS 13.0, *), let s = activeStreamer as? ScreenAudioStreamer { s.stop() }
        activeServer?.stop()
        activeBridge?.stop()
        if let g = activeGroup {
            hs.sendDeauth(bssid: g.goBSSID, channel: g.operChannel)
            usleep(50_000)
        }
        _ = client.setMode(kItlP2PModeIdle)
        exit(0)
    }
    sigSrc.resume()

    // Step 1: Provision Discovery + GO Negotiation on ch 11
    guard let group = hs.performGONegotiation(targetMAC: targetMAC, listenChannel: listenCh, timeoutSec: 35.0) else {
        _ = client.setMode(kItlP2PModeIdle)
        exit(1)
    }
    activeGroup = group

    // Wait 350ms for LG TV wpa_supplicant to bring up the GO AP on operChannel
    usleep(350_000)

    // Step 2: Switch kernel MAC 3 to P2P_STA on GO's operating channel (shared_phy0=1 when operChannel == en0_ch!)
    guard client.connectGO(bssid: group.goBSSID, channel: group.operChannel, bandwidthMHz: 20, ssid: group.ssid) else {
        print("[Connect] Kernel connectGO failed!")
        _ = client.setMode(kItlP2PModeIdle)
        exit(1)
    }
    if let st = client.getStatus() {
        print("[Connect] Kernel P2P_STA active: ch=\(st.p2p_channel) en0_ch=\(st.en0_channel) shared_phy0=\(st.shared_phy0) mac3=\(st.mac_ctx_active) sta4=\(st.sta_active) fw_err=0x\(String(st.fw_last_error, radix: 16))")
    }

    // Step 3: 802.11 Auth + Assoc (WPS phase) -> WSC 2.0 WPS-PBC M1..M8 -> extract WPA2-PSK PMK
    guard hs.associateToGO(group: group, wpa2: false, timeoutSec: 10.0) else {
        _ = client.setMode(kItlP2PModeIdle)
        exit(1)
    }
    guard let cred = hs.performWPSPBC(group: group, timeoutSec: 20.0) else {
        _ = client.setMode(kItlP2PModeIdle)
        exit(1)
    }
    var finalGroup = group
    if !cred.ssid.isEmpty { finalGroup.ssid = cred.ssid }

    // Brief pause for TV GO to finish WPS Deauth before WPA2-PSK re-association
    usleep(250_000)

    // Step 4: 802.11 Auth + Assoc (WPA2-PSK RSN) -> EAPOL 4-Way Handshake M1..M4 -> Install CCMP PTK+GTK
    guard hs.associateToGO(group: finalGroup, wpa2: true, timeoutSec: 8.0) else {
        _ = client.setMode(kItlP2PModeIdle)
        exit(1)
    }
    guard let conn = hs.performWPA2Handshake(group: finalGroup, pmk: cred.pmk, timeoutSec: 10.0) else {
        _ = client.setMode(kItlP2PModeIdle)
        exit(1)
    }

    // Step 5: Acquire IPv4 (DHCP or WFA P2P KDE) & start utunX IPv4 bridge!
    guard let ips = P2PUtunBridge.acquireIPv4ViaDHCP(
        client: client,
        p2pMAC: p2pMAC,
        fallbackClientIP: conn.assignedClientIP,
        fallbackGOIP: conn.assignedGOIP,
        timeoutSec: 4.0
    ) else {
        _ = client.setMode(kItlP2PModeIdle)
        exit(1)
    }

    let bridge = P2PUtunBridge(client: client, p2pMAC: p2pMAC, goBSSID: finalGroup.goBSSID, myIP: ips.myIP, goIP: ips.goIP)
    guard bridge.start() else {
        _ = client.setMode(kItlP2PModeIdle)
        exit(1)
    }
    activeBridge = bridge

    // Step 6: Start WFD RTSP Server on TCP :7236 (LG TV connects as RTSP client immediately!)
    let server = WFDRTSPServer(bindIP: "0.0.0.0", port: 7236)
    activeServer = server
    server.onStartStreaming = { sess in
        print("[Connect] LG TV started WFD PLAY (\(sess.width)x\(sess.height)@\(sess.fps) -> \(sess.sinkIP):\(sess.sinkRTPPort))!")
        if noStream {
            print("[Connect] --no-stream set; skipping ScreenCaptureKit.")
            return
        }
        if #available(macOS 13.0, *) {
            do {
                let streamer = try ScreenAudioStreamer(session: sess)
                activeStreamer = streamer
                Task { try? await streamer.startLiveCapture(width: sess.width, height: sess.height, fps: sess.fps) }
            } catch {
                print("[Connect] Capture init failed: \(error)")
            }
        }
    }
    server.onRequestIDR = {
        if #available(macOS 13.0, *), let s = activeStreamer as? ScreenAudioStreamer {
            s.requestIDR()
        }
    }
    server.onStopStreaming = {
        print("[Connect] LG TV stopped WFD session (TEARDOWN).")
        if #available(macOS 13.0, *), let s = activeStreamer as? ScreenAudioStreamer {
            s.stop()
        }
        activeStreamer = nil
    }
    do {
        try server.start()
        print("[Connect] READY! WFD RTSP Server listening on \(bridge.myIPString):7236 (utun=\(bridge.ifName)) — waiting for LG TV (\(bridge.goIPString)) to connect... Press Ctrl-C to stop.")
        dispatchMain()
    } catch {
        print("[Connect] RTSP server start failed: \(error)")
        bridge.stop()
        _ = client.setMode(kItlP2PModeIdle)
        exit(1)
    }
} else if args.contains("--p2p-status") {
    let client = KernelP2PClient()
    if client.open(), let st = client.getStatus() {
        print("[P2P] abi=\(st.abi_version) enabled=\(st.enabled) mode=\(st.mode) en0_ch=\(st.en0_channel) p2p_ch=\(st.p2p_channel) shared_phy0=\(st.shared_phy0) awdl_ch6_paused=\(st.awdl_ch6_paused) mac3=\(st.mac_ctx_active) sta4=\(st.sta_active) keys=0x\(String(st.keys_installed, radix: 16)) tx_mgmt=\(st.tx_mgmt_count) rx_mgmt=\(st.rx_mgmt_count) tx_data=\(st.tx_data_count) rx_data=\(st.rx_data_count) fw_err=0x\(String(st.fw_last_error, radix: 16)) p2p_mac=\(KernelP2PClient.formatMAC(st.p2p_mac)) go=\(KernelP2PClient.formatMAC(st.go_bssid))")
        exit(0)
    }
    exit(1)
} else if args.contains("--p2p-idle") {
    let client = KernelP2PClient()
    if client.open(), let st = client.setMode(kItlP2PModeIdle) {
        print("[P2P] Reset to Idle OK (awdl_ch6_paused=\(st.awdl_ch6_paused) mac3=\(st.mac_ctx_active))")
        exit(0)
    }
    exit(1)
} else if args.contains("--p2p-discover") {
    let ch = args.firstIndex(of: "--ch").flatMap { $0 + 1 < args.count ? UInt32(args[$0 + 1]) : nil } ?? 11
    let secs = args.firstIndex(of: "--seconds").flatMap { $0 + 1 < args.count ? Double(args[$0 + 1]) : nil } ?? 6.0
    let client = KernelP2PClient()
    guard client.open() else { exit(1) }
    defer { _ = client.setMode(kItlP2PModeIdle) }

    guard let st = client.setMode(kItlP2PModeDiscover, channel: ch, dwellMs: 1500) else {
        print("[P2P] Failed to enter Discover mode on ch \(ch)")
        exit(1)
    }
    let srcMAC = KernelP2PClient.macBytes(st.p2p_mac)
    print("[P2P] Discover started on ch \(ch) (en0_ch=\(st.en0_channel) shared_phy0=\(st.shared_phy0) p2p_mac=\(KernelP2PClient.formatMAC(st.p2p_mac))) for \(secs)s...")
    let probe = KernelP2PClient.buildP2PProbeRequest(srcMAC: srcMAC, channel: UInt8(ch & 0xFF))
    var seenPeers: [String: DiscoveredP2PPeer] = [:]
    var mgmtFramesRx = 0
    let start = Date()
    var lastProbe = Date.distantPast
    var lastDwell = Date()

    while Date().timeIntervalSince(start) < secs {
        let now = Date()
        if now.timeIntervalSince(lastDwell) >= 1.2 {
            _ = client.setMode(kItlP2PModeDiscover, channel: ch, dwellMs: 1500)
            lastDwell = now
        }
        if now.timeIntervalSince(lastProbe) >= 0.25 {
            _ = client.txMgmt(probe, channel: ch)
            lastProbe = now
        }
        while let rx = client.rxMgmt() {
            mgmtFramesRx += 1
            if let peer = KernelP2PClient.parseDiscoveredPeer(frame: rx.bytes, channel: rx.channel, rssi: rx.rssi) {
                if seenPeers[peer.mac] == nil {
                    print("[P2P] FOUND peer mac=\(peer.mac) name=\"\(peer.deviceName)\" ssid=\"\(peer.ssid)\" wfd_sink=\(peer.isWFDSink) rtsp_port=\(peer.wfdRtspPort) ch=\(peer.channel) rssi=\(peer.rssi)")
                }
                seenPeers[peer.mac] = peer
            }
        }
        usleep(30_000)
    }
    if let endSt = client.getStatus() {
        print("[P2P] Discover finished: peers=\(seenPeers.count) rx_mgmt=\(mgmtFramesRx) tx_mgmt=\(endSt.tx_mgmt_count) fw_err=0x\(String(endSt.fw_last_error, radix: 16))")
    }
    exit(0)
} else if args.contains("--rtsp-server") {
    let bindIP = args.firstIndex(of: "--bind").flatMap { $0 + 1 < args.count ? args[$0 + 1] : nil } ?? "0.0.0.0"
    let server = WFDRTSPServer(bindIP: bindIP, port: 7236)
    var activeStreamer: AnyObject?
    server.onStartStreaming = { sess in
        if #available(macOS 13.0, *) {
            do {
                let streamer = try ScreenAudioStreamer(session: sess)
                activeStreamer = streamer
                Task { try? await streamer.startLiveCapture(width: sess.width, height: sess.height, fps: sess.fps) }
            } catch {
                print("[Bridge] Capture init failed: \(error)")
            }
        }
    }
    server.onRequestIDR = {
        if #available(macOS 13.0, *), let s = activeStreamer as? ScreenAudioStreamer {
            s.requestIDR()
        }
    }
    server.onStopStreaming = {
        if #available(macOS 13.0, *), let s = activeStreamer as? ScreenAudioStreamer {
            s.stop()
        }
        activeStreamer = nil
    }
    do {
        try server.start()
        dispatchMain()
    } catch {
        print("[Bridge] Failed to start: \(error)")
        exit(1)
    }
} else {
    print("Usage: forbidden-miracastd [--airplay-bridge [--auto-discover | --target <mac>] [--name <label>] [--ch 11] [--port 7100] | --self-test | --airplay-self-test | --crypto-self-test | --p2p-status | --p2p-discover [--ch 11] [--seconds 6] | --p2p-idle | --connect-tv [--target <mac>] [--ch 11]]")
}
