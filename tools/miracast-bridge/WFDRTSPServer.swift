import Foundation
import Darwin

// Wi-Fi Display (Miracast) R1 RTSP Source Server (TCP port 7236)
// Tailored and verified against LG 43LM6300PSB (/usr/sbin/miracast) exact header dialect.

struct WFDNegotiatedSession {
    let sinkIP: String
    let sinkRTPPort: UInt16
    let serverRTPPort: UInt16
    let width: Int
    let height: Int
    let fps: Int
    let useLPCM: Bool
    let sessionID: String
}

final class WFDRTSPServer {
    let bindIP: String
    let port: UInt16

    var onStartStreaming: ((WFDNegotiatedSession) -> Void)?
    var onRequestIDR: (() -> Void)?
    var onStopStreaming: (() -> Void)?

    private let stateLock = NSLock()
    private var listenFD: Int32 = -1
    private var activeClientFD: Int32 = -1
    private var activeKeepaliveTimer: DispatchSourceTimer?
    private var running = false
    private let queue = DispatchQueue(label: "org.forbiddenitlwm.miracast.rtsp", qos: .userInteractive)

    init(bindIP: String = "0.0.0.0", port: UInt16 = 7236) {
        self.bindIP = bindIP
        self.port = port
    }

    func start() throws {
        let fd = socket(AF_INET, SOCK_STREAM, 0)
        guard fd >= 0 else { throw NSError(domain: NSPOSIXErrorDomain, code: Int(errno)) }

        var one: Int32 = 1
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, socklen_t(MemoryLayout<Int32>.size))

        var addr = sockaddr_in()
        addr.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
        addr.sin_family = sa_family_t(AF_INET)
        addr.sin_port = port.bigEndian
        inet_pton(AF_INET, bindIP, &addr.sin_addr)

        let bindRes = withUnsafePointer(to: &addr) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                bind(fd, $0, socklen_t(MemoryLayout<sockaddr_in>.size))
            }
        }
        guard bindRes == 0 else {
            let err = errno
            close(fd)
            throw NSError(domain: NSPOSIXErrorDomain, code: Int(err))
        }
        guard listen(fd, 4) == 0 else {
            let err = errno
            close(fd)
            throw NSError(domain: NSPOSIXErrorDomain, code: Int(err))
        }

        stateLock.lock()
        self.listenFD = fd
        self.running = true
        stateLock.unlock()
        print("[WFD-RTSP] Listening on \(bindIP):\(port)")

        queue.async { [weak self] in
            self?.acceptLoop()
        }
    }

    func stop() {
        stateLock.lock()
        running = false
        let lfd = listenFD
        listenFD = -1
        let cfd = activeClientFD
        let timer = activeKeepaliveTimer
        activeKeepaliveTimer = nil
        stateLock.unlock()

        timer?.cancel()
        if cfd >= 0 {
            // Wake handleClient()'s blocking recv() immediately; handleClient defer closes cfd once.
            _ = shutdown(cfd, SHUT_RDWR)
        }
        if lfd >= 0 {
            _ = shutdown(lfd, SHUT_RDWR)
            close(lfd)
        }
    }

    private func acceptLoop() {
        while true {
            stateLock.lock()
            let isRunning = running
            let lfd = listenFD
            stateLock.unlock()
            guard isRunning && lfd >= 0 else { break }

            var clientAddr = sockaddr_in()
            var len = socklen_t(MemoryLayout<sockaddr_in>.size)
            let cfd = withUnsafeMutablePointer(to: &clientAddr) {
                $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                    accept(lfd, $0, &len)
                }
            }
            if cfd < 0 {
                stateLock.lock()
                let stillRunning = running
                stateLock.unlock()
                if !stillRunning { break }
                continue
            }

            stateLock.lock()
            let prevCFD = activeClientFD
            activeClientFD = cfd
            stateLock.unlock()
            if prevCFD >= 0 {
                _ = shutdown(prevCFD, SHUT_RDWR)
            }

            var ipBuf = [CChar](repeating: 0, count: Int(INET_ADDRSTRLEN))
            var sinAddr = clientAddr.sin_addr
            inet_ntop(AF_INET, &sinAddr, &ipBuf, socklen_t(INET_ADDRSTRLEN))
            let sinkIP = String(cString: ipBuf)
            print("[WFD-RTSP] Sink connected from \(sinkIP)")

            // Determine our local IP on this socket for wfd_presentation_URL
            var localAddr = sockaddr_in()
            var localLen = socklen_t(MemoryLayout<sockaddr_in>.size)
            var localIP = bindIP == "0.0.0.0" ? "192.168.49.10" : bindIP
            if withUnsafeMutablePointer(to: &localAddr, {
                $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                    getsockname(cfd, $0, &localLen)
                }
            }) == 0 {
                var lBuf = [CChar](repeating: 0, count: Int(INET_ADDRSTRLEN))
                var lAddr = localAddr.sin_addr
                inet_ntop(AF_INET, &lAddr, &lBuf, socklen_t(INET_ADDRSTRLEN))
                localIP = String(cString: lBuf)
            }

            let finalLocalIP = localIP
            DispatchQueue.global(qos: .userInteractive).async { [weak self] in
                self?.handleClient(fd: cfd, sinkIP: sinkIP, localIP: finalLocalIP)
            }
        }
    }

    private func sendAll(fd: Int32, text: String) -> Bool {
        let data = Array(text.utf8)
        var sent = 0
        while sent < data.count {
            let n = data.withUnsafeBytes { ptr in
                send(fd, ptr.baseAddress!.advanced(by: sent), data.count - sent, 0)
            }
            if n <= 0 { return false }
            sent += n
        }
        return true
    }

    private struct RTSPMessage {
        let firstLine: String
        let headers: [String: String]
        let body: String
    }

    private func readMessage(fd: Int32, buffer: inout Data) -> RTSPMessage? {
        let sep = Data("\r\n\r\n".utf8)
        var tmp = [UInt8](repeating: 0, count: 4096)

        while true {
            if let range = buffer.range(of: sep) {
                let headerData = buffer.subdata(in: 0..<range.lowerBound)
                let headerStr = String(data: headerData, encoding: .utf8) ?? ""
                let lines = headerStr.components(separatedBy: "\r\n")
                let firstLine = lines.first ?? ""
                var headers: [String: String] = [:]
                for line in lines.dropFirst() {
                    if let idx = line.firstIndex(of: ":") {
                        let k = line[..<idx].trimmingCharacters(in: .whitespaces).lowercased()
                        let v = line[line.index(after: idx)...].trimmingCharacters(in: .whitespaces)
                        headers[k] = v
                    }
                }
                let contentLen = Int(headers["content-length"] ?? "0") ?? 0
                let totalNeeded = range.upperBound + contentLen
                if buffer.count >= totalNeeded {
                    let bodyData = buffer.subdata(in: range.upperBound..<totalNeeded)
                    buffer.removeSubrange(0..<totalNeeded)
                    let bodyStr = String(data: bodyData, encoding: .utf8) ?? ""
                    return RTSPMessage(firstLine: firstLine, headers: headers, body: bodyStr)
                }
            }
            let n = recv(fd, &tmp, tmp.count, 0)
            if n <= 0 { return nil }
            buffer.append(tmp, count: n)
        }
    }

    private func handleClient(fd: Int32, sinkIP: String, localIP: String) {
        defer {
            stateLock.lock()
            if activeClientFD == fd {
                activeClientFD = -1
            }
            let stillRunning = running
            stateLock.unlock()
            close(fd)
            print("[WFD-RTSP] Session closed (\(sinkIP))")
            if stillRunning {
                onStopStreaming?()
            }
        }

        // Disable Nagle for instant RTSP signaling
        var one: Int32 = 1
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, socklen_t(MemoryLayout<Int32>.size))

        var rxBuf = Data()
        var cseq = 1
        let sessionID = String(format: "%08X", UInt32.random(in: 1...UInt32.max))

        // --- M1: Source -> Sink OPTIONS ---
        let m1 = "OPTIONS * RTSP/1.0\r\nCSeq: \(cseq)\r\nRequire: org.wfa.wfd1.0\r\n\r\n"
        cseq += 1
        guard sendAll(fd: fd, text: m1),
              let m1Resp = readMessage(fd: fd, buffer: &rxBuf),
              m1Resp.firstLine.contains("200") else {
            print("[WFD-RTSP] M1 failed")
            return
        }
        print("[WFD-RTSP] M1 OK")

        // --- M2: Sink -> Source OPTIONS ---
        guard let m2Req = readMessage(fd: fd, buffer: &rxBuf),
              m2Req.firstLine.hasPrefix("OPTIONS") else {
            print("[WFD-RTSP] M2 expected OPTIONS")
            return
        }
        let m2CSeq = m2Req.headers["cseq"] ?? "1"
        let m2Resp = "RTSP/1.0 200 OK\r\nCSeq: \(m2CSeq)\r\nPublic: org.wfa.wfd1.0, SETUP, TEARDOWN, PLAY, PAUSE, GET_PARAMETER, SET_PARAMETER\r\n\r\n"
        guard sendAll(fd: fd, text: m2Resp) else { return }
        print("[WFD-RTSP] M2 OK")

        // --- M3: Source -> Sink GET_PARAMETER (discover LG TV capabilities) ---
        let m3Body = [
            "wfd_video_formats",
            "wfd_audio_codecs",
            "wfd_client_rtp_ports",
            "wfd_content_protection",
            "wfd_uibc_capability"
        ].joined(separator: "\r\n") + "\r\n"
        let m3 = "GET_PARAMETER rtsp://localhost/wfd1.0 RTSP/1.0\r\nCSeq: \(cseq)\r\nContent-Type: text/parameters\r\nContent-Length: \(m3Body.utf8.count)\r\n\r\n\(m3Body)"
        cseq += 1
        guard sendAll(fd: fd, text: m3),
              let m3Resp = readMessage(fd: fd, buffer: &rxBuf),
              m3Resp.firstLine.contains("200") else {
            print("[WFD-RTSP] M3 failed")
            return
        }
        print("[WFD-RTSP] M3 OK:\n\(m3Resp.body.trimmingCharacters(in: .whitespacesAndNewlines))")

        let (sinkPort, width, height, fps, ceaMaskHex, profileHex, levelHex, supportsAAC) = parseM3(body: m3Resp.body)
        let audioCodecLine = supportsAAC ? "wfd_audio_codecs: AAC 00000001 00" : "wfd_audio_codecs: LPCM 00000002 00"
        print("[WFD-RTSP] Negotiated \(width)x\(height)@\(fps)fps audio=\(supportsAAC ? "AAC-LC-48k" : "LPCM-48k") -> sink UDP port \(sinkPort)")

        // --- M4: Source -> Sink SET_PARAMETER ---
        // Choose native index: CEA 1080p60 = idx 7 -> (7<<3)=0x38, 1080p30 = idx 5 -> 0x28, 720p60 = idx 4 -> 0x20
        let nativeHex: String = (width == 1920 && fps == 60) ? "38" : (width == 1920 ? "28" : "20")
        let videoFmtLine = "wfd_video_formats: \(nativeHex) 00 \(profileHex) \(levelHex) \(ceaMaskHex) 00000000 00000000 00 0000 0000 00 none none"
        let m4Body = [
            videoFmtLine,
            audioCodecLine,
            "wfd_presentation_URL: rtsp://\(localIP)/wfd1.0/streamid=0 none",
            "wfd_client_rtp_ports: RTP/AVP/UDP;unicast \(sinkPort) 0 mode=play"
        ].joined(separator: "\r\n") + "\r\n"
        let m4 = "SET_PARAMETER rtsp://localhost/wfd1.0 RTSP/1.0\r\nCSeq: \(cseq)\r\nContent-Type: text/parameters\r\nContent-Length: \(m4Body.utf8.count)\r\n\r\n\(m4Body)"
        cseq += 1
        guard sendAll(fd: fd, text: m4),
              let m4Resp = readMessage(fd: fd, buffer: &rxBuf),
              m4Resp.firstLine.contains("200") else {
            print("[WFD-RTSP] M4 failed")
            return
        }
        print("[WFD-RTSP] M4 OK")

        // --- M5: Source -> Sink SET_PARAMETER (wfd_trigger_method: SETUP) ---
        let m5Body = "wfd_trigger_method: SETUP\r\n"
        let m5 = "SET_PARAMETER rtsp://localhost/wfd1.0 RTSP/1.0\r\nCSeq: \(cseq)\r\nContent-Type: text/parameters\r\nContent-Length: \(m5Body.utf8.count)\r\n\r\n\(m5Body)"
        cseq += 1
        guard sendAll(fd: fd, text: m5),
              let m5Resp = readMessage(fd: fd, buffer: &rxBuf),
              m5Resp.firstLine.contains("200") else {
            print("[WFD-RTSP] M5 failed")
            return
        }
        print("[WFD-RTSP] M5 OK")

        // --- M6 (SETUP), M7 (PLAY), M13 (IDR), M16 (Keepalive), M8 (TEARDOWN) Loop ---
        let serverRTPPort: UInt16 = 19000
        var streaming = false
        var keepaliveTimer: DispatchSourceTimer?
        defer { keepaliveTimer?.cancel() }

        while let req = readMessage(fd: fd, buffer: &rxBuf) {
            let rCSeq = req.headers["cseq"] ?? "1"
            if req.firstLine.hasPrefix("SETUP ") {
                let resp = "RTSP/1.0 200 OK\r\nCSeq: \(rCSeq)\r\nSession: \(sessionID);timeout=60\r\nTransport: RTP/AVP/UDP;unicast;client_port=\(sinkPort);server_port=\(serverRTPPort)\r\n\r\n"
                guard sendAll(fd: fd, text: resp) else { break }
                print("[WFD-RTSP] M6 SETUP OK (Session \(sessionID))")
            } else if req.firstLine.hasPrefix("PLAY ") {
                let resp = "RTSP/1.0 200 OK\r\nCSeq: \(rCSeq)\r\nSession: \(sessionID)\r\n\r\n"
                guard sendAll(fd: fd, text: resp) else { break }
                print("[WFD-RTSP] M7 PLAY OK — starting hardware H.264 + LPCM stream!")
                streaming = true
                // Start WFD M16 keepalive every 25s so LG TV never hits 60s timeout
                let timer = DispatchSource.makeTimerSource(queue: DispatchQueue.global(qos: .utility))
                timer.schedule(deadline: .now() + 25, repeating: 25)
                timer.setEventHandler { [weak self] in
                    guard let self = self else { return }
                    cseq += 1
                    let m16 = "GET_PARAMETER rtsp://localhost/wfd1.0 RTSP/1.0\r\nCSeq: \(cseq)\r\nSession: \(sessionID)\r\n\r\n"
                    _ = self.sendAll(fd: fd, text: m16)
                }
                timer.resume()
                keepaliveTimer = timer
                stateLock.lock()
                activeKeepaliveTimer = timer
                stateLock.unlock()
                let sess = WFDNegotiatedSession(
                    sinkIP: sinkIP,
                    sinkRTPPort: sinkPort,
                    serverRTPPort: serverRTPPort,
                    width: width,
                    height: height,
                    fps: fps,
                    useLPCM: !supportsAAC,
                    sessionID: sessionID
                )
                onStartStreaming?(sess)
            } else if req.firstLine.hasPrefix("SET_PARAMETER ") {
                let resp = "RTSP/1.0 200 OK\r\nCSeq: \(rCSeq)\r\n\r\n"
                _ = sendAll(fd: fd, text: resp)
                if req.body.contains("wfd_idr_request") {
                    print("[WFD-RTSP] M13 IDR request from TV -> forcing keyframe")
                    onRequestIDR?()
                }
            } else if req.firstLine.hasPrefix("GET_PARAMETER ") {
                let resp = "RTSP/1.0 200 OK\r\nCSeq: \(rCSeq)\r\n\r\n"
                _ = sendAll(fd: fd, text: resp)
            } else if req.firstLine.hasPrefix("PAUSE ") {
                let resp = "RTSP/1.0 200 OK\r\nCSeq: \(rCSeq)\r\nSession: \(sessionID)\r\n\r\n"
                _ = sendAll(fd: fd, text: resp)
            } else if req.firstLine.hasPrefix("TEARDOWN ") {
                let resp = "RTSP/1.0 200 OK\r\nCSeq: \(rCSeq)\r\nSession: \(sessionID)\r\n\r\n"
                _ = sendAll(fd: fd, text: resp)
                print("[WFD-RTSP] M8 TEARDOWN received")
                break
            } else if req.firstLine.hasPrefix("RTSP/1.0 200") {
                // Keepalive M16 reply
                continue
            } else {
                let resp = "RTSP/1.0 200 OK\r\nCSeq: \(rCSeq)\r\n\r\n"
                _ = sendAll(fd: fd, text: resp)
            }
            if streaming {
                // Keep socket responsive for M13/M8
            }
        }
    }

    private func parseM3(body: String) -> (UInt16, Int, Int, Int, String, String, String, Bool) {
        var rtpPort: UInt16 = 1028
        var width = 1920, height = 1080, fps = 60
        var ceaMaskHex = "00000080" // 1920x1080p60
        var profileHex = "02"       // High / Constrained High
        var levelHex = "10"         // Level 4.2 (supports 1080p60)
        var supportsAAC = false

        for rawLine in body.components(separatedBy: "\r\n") {
            let line = rawLine.trimmingCharacters(in: .whitespaces)
            if line.hasPrefix("wfd_audio_codecs:") {
                if line.contains("AAC ") {
                    supportsAAC = true
                }
            } else if line.hasPrefix("wfd_client_rtp_ports:") {
                let parts = line.components(separatedBy: .whitespaces).filter { !$0.isEmpty }
                for p in parts {
                    if let portVal = UInt16(p), portVal >= 1024 {
                        rtpPort = portVal
                        break
                    }
                }
            } else if line.hasPrefix("wfd_video_formats:") {
                // wfd_video_formats: <native> <pref> <profile> <level> <cea_hex> ...
                let val = line.replacingOccurrences(of: "wfd_video_formats:", with: "").trimmingCharacters(in: .whitespaces)
                let tokens = val.components(separatedBy: .whitespaces).filter { !$0.isEmpty }
                if tokens.count >= 5,
                   let prof = UInt32(tokens[2], radix: 16),
                   let lvl = UInt32(tokens[3], radix: 16),
                   let cea = UInt32(tokens[4], radix: 16) {
                    profileHex = (prof & 0x02) != 0 ? "02" : "01"
                    if (cea & 0x0000_0080) != 0 && (lvl & 0x10) != 0 {
                        width = 1920; height = 1080; fps = 60; ceaMaskHex = "00000080"; levelHex = "10"
                    } else if (cea & 0x0000_0020) != 0 {
                        width = 1920; height = 1080; fps = 30; ceaMaskHex = "00000020"; levelHex = (lvl & 0x08) != 0 ? "08" : "04"
                    } else {
                        width = 1280; height = 720; fps = 60; ceaMaskHex = "00000010"; levelHex = "04"
                    }
                }
            }
        }
        return (rtpPort, width, height, fps, ceaMaskHex, profileHex, levelHex, supportsAAC)
    }
}
