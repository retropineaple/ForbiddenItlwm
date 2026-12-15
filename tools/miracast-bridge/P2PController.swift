import Foundation
import IOKit

// Userspace P2P/WFD client that connects to ForbiddenItlwm.teste.kext's ItlP2PService
// (IOUserClient) and constructs/parses Wi-Fi Direct / Wi-Fi Display frames.

struct DiscoveredP2PPeer {
    let mac: String
    let ssid: String
    let deviceName: String
    let isWFDSink: Bool
    let wfdRtspPort: UInt16
    let channel: UInt32
    let rssi: Int32
}

final class KernelP2PClient {
    private var conn: io_connect_t = 0

    func open() -> Bool {
        let matching = IOServiceMatching("ItlP2PService")
        let service = IOServiceGetMatchingService(kIOMainPortDefault, matching)
        guard service != 0 else {
            print("[P2P] ItlP2PService not found in IORegistry (load ForbiddenItlwm.teste.kext with -itltestep2p)")
            return false
        }
        defer { IOObjectRelease(service) }
        let kr = IOServiceOpen(service, mach_task_self_, 0, &conn)
        guard kr == KERN_SUCCESS else {
            print("[P2P] IOServiceOpen failed: 0x\(String(kr, radix: 16)) (run with sudo for admin access)")
            return false
        }
        return true
    }

    func close() {
        if conn != 0 {
            IOServiceClose(conn)
            conn = 0
        }
    }

    deinit { close() }

    static func formatMAC(_ tuple: (UInt8, UInt8, UInt8, UInt8, UInt8, UInt8)) -> String {
        return String(format: "%02x:%02x:%02x:%02x:%02x:%02x",
                      tuple.0, tuple.1, tuple.2, tuple.3, tuple.4, tuple.5)
    }

    static func macBytes(_ tuple: (UInt8, UInt8, UInt8, UInt8, UInt8, UInt8)) -> [UInt8] {
        return [tuple.0, tuple.1, tuple.2, tuple.3, tuple.4, tuple.5]
    }

    func getStatus() -> ItlP2PStatus? {
        guard conn != 0 else { return nil }
        var st = ItlP2PStatus()
        var outSize = MemoryLayout<ItlP2PStatus>.size
        let kr = IOConnectCallStructMethod(conn, UInt32(kItlP2PSelectorGetStatus.rawValue), nil, 0, &st, &outSize)
        return kr == KERN_SUCCESS ? st : nil
    }

    func setMode(_ mode: ItlP2PMode, channel: UInt32 = 11, dwellMs: UInt32 = 1000) -> ItlP2PStatus? {
        guard conn != 0 else { return nil }
        var req = ItlP2PModeRequest(abi_version: ITL_P2P_ABI_VERSION, mode: UInt32(mode.rawValue), channel: channel, dwell_ms: dwellMs)
        var st = ItlP2PStatus()
        var outSize = MemoryLayout<ItlP2PStatus>.size
        let kr = IOConnectCallStructMethod(conn, UInt32(kItlP2PSelectorSetMode.rawValue), &req, MemoryLayout<ItlP2PModeRequest>.size, &st, &outSize)
        if kr != KERN_SUCCESS {
            print("[P2P] setMode(\(mode.rawValue), ch=\(channel)) failed: 0x\(String(kr, radix: 16)) fw_err=0x\(String(st.fw_last_error, radix: 16))")
            return nil
        }
        return st
    }

    func txMgmt(_ bytes: [UInt8], channel: UInt32) -> Bool {
        guard conn != 0, bytes.count >= 24, bytes.count <= Int(ITL_P2P_MAX_FRAME_LEN) else { return false }
        var frame = ItlP2PFrame()
        frame.abi_version = ITL_P2P_ABI_VERSION
        frame.length = UInt32(bytes.count)
        frame.channel = channel
        withUnsafeMutableBytes(of: &frame.data) { dst in
            bytes.withUnsafeBytes { src in
                dst.copyMemory(from: src)
            }
        }
        let kr = IOConnectCallStructMethod(conn, UInt32(kItlP2PSelectorTxMgmt.rawValue), &frame, MemoryLayout<ItlP2PFrame>.size, nil, nil)
        return kr == KERN_SUCCESS
    }

    func rxMgmt() -> (bytes: [UInt8], channel: UInt32, rssi: Int32)? {
        guard conn != 0 else { return nil }
        var frame = ItlP2PFrame()
        var outSize = MemoryLayout<ItlP2PFrame>.size
        let kr = IOConnectCallStructMethod(conn, UInt32(kItlP2PSelectorRxMgmt.rawValue), nil, 0, &frame, &outSize)
        guard kr == KERN_SUCCESS, frame.length >= 24, frame.length <= ITL_P2P_MAX_FRAME_LEN else { return nil }
        var out = [UInt8](repeating: 0, count: Int(frame.length))
        withUnsafeBytes(of: &frame.data) { src in
            out.withUnsafeMutableBytes { dst in
                dst.copyMemory(from: UnsafeRawBufferPointer(start: src.baseAddress, count: Int(frame.length)))
            }
        }
        return (out, frame.channel, frame.rssi)
    }

    func connectGO(bssid: [UInt8], channel: UInt32, bandwidthMHz: UInt32 = 20, ssid: String = "") -> Bool {
        guard conn != 0, bssid.count == 6 else { return false }
        var req = ItlP2PConnectGORequest()
        req.abi_version = ITL_P2P_ABI_VERSION
        req.channel = channel
        req.bandwidth_mhz = bandwidthMHz
        req.go_bssid = (bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5])
        let ssidBytes = Array(ssid.utf8.prefix(Int(ITL_P2P_MAX_SSID_LEN)))
        req.ssid_len = UInt8(ssidBytes.count)
        withUnsafeMutableBytes(of: &req.ssid) { dst in
            ssidBytes.withUnsafeBytes { src in
                dst.copyMemory(from: src)
            }
        }
        let kr = IOConnectCallStructMethod(conn, UInt32(kItlP2PSelectorConnectGO.rawValue), &req, MemoryLayout<ItlP2PConnectGORequest>.size, nil, nil)
        return kr == KERN_SUCCESS
    }

    func installKey(type: ItlP2PKeyType, index: UInt8, key: [UInt8]) -> Bool {
        guard conn != 0, key.count == 16 else { return false }
        var req = ItlP2PKeyRequest()
        req.abi_version = ITL_P2P_ABI_VERSION
        req.key_type = UInt32(type.rawValue)
        req.key_index = index
        req.key_len = 16
        withUnsafeMutableBytes(of: &req.key) { dst in
            key.withUnsafeBytes { src in
                dst.copyMemory(from: src)
            }
        }
        let kr = IOConnectCallStructMethod(conn, UInt32(kItlP2PSelectorInstallKey.rawValue), &req, MemoryLayout<ItlP2PKeyRequest>.size, nil, nil)
        return kr == KERN_SUCCESS
    }

    func txData(_ eth: [UInt8]) -> Bool {
        guard conn != 0, eth.count >= 14, eth.count <= Int(ITL_P2P_MAX_FRAME_LEN) - 34 else { return false }
        var frame = ItlP2PFrame()
        frame.abi_version = ITL_P2P_ABI_VERSION
        frame.length = UInt32(eth.count)
        withUnsafeMutableBytes(of: &frame.data) { dst in
            eth.withUnsafeBytes { src in
                dst.copyMemory(from: src)
            }
        }
        let kr = IOConnectCallStructMethod(conn, UInt32(kItlP2PSelectorTxData.rawValue), &frame, MemoryLayout<ItlP2PFrame>.size, nil, nil)
        return kr == KERN_SUCCESS
    }

    func rxData() -> [UInt8]? {
        guard conn != 0 else { return nil }
        var frame = ItlP2PFrame()
        var outSize = MemoryLayout<ItlP2PFrame>.size
        let kr = IOConnectCallStructMethod(conn, UInt32(kItlP2PSelectorRxData.rawValue), nil, 0, &frame, &outSize)
        guard kr == KERN_SUCCESS, frame.length >= 14, frame.length <= ITL_P2P_MAX_FRAME_LEN else { return nil }
        var out = [UInt8](repeating: 0, count: Int(frame.length))
        withUnsafeBytes(of: &frame.data) { src in
            out.withUnsafeMutableBytes { dst in
                dst.copyMemory(from: UnsafeRawBufferPointer(start: src.baseAddress, count: Int(frame.length)))
            }
        }
        return out
    }

    /// Build Wi-Fi Display IE (OUI 50:6F:9A:0A) advertising WFD Source + RTSP port 7236 + session available.
    static func buildWFDSourceIE(rtspPort: UInt16 = 7236) -> [UInt8] {
        let sub0: [UInt8] = [
            0x00, 0x00, 0x06,
            0x00, 0x10,
            UInt8((rtspPort >> 8) & 0xFF), UInt8(rtspPort & 0xFF),
            0x00, 0x32
        ]
        var ie: [UInt8] = [0xDD, UInt8(4 + sub0.count), 0x50, 0x6F, 0x9A, 0x0A]
        ie.append(contentsOf: sub0)
        return ie
    }

    /// Build P2P Probe Request (802.11 management frame) targeting LG TV on channel 11 with P2P + WFD Source IEs.
    static func buildP2PProbeRequest(srcMAC: [UInt8], channel: UInt8 = 11) -> [UInt8] {
        var f: [UInt8] = [
            0x40, 0x00,                         // Frame Control: Probe Request
            0x00, 0x00,                         // Duration
            0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF  // DA: broadcast
        ]
        f.append(contentsOf: srcMAC)            // SA: our P2P MAC
        f.append(contentsOf: [0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF]) // BSSID: wildcard
        f.append(contentsOf: [0x00, 0x00])      // Seq ctrl

        // SSID IE: "DIRECT-"
        let directSSID = Array("DIRECT-".utf8)
        f.append(0x00)
        f.append(UInt8(directSSID.count))
        f.append(contentsOf: directSSID)

        // Supported Rates IE (6..54 Mbps OFDM — Wi-Fi Direct forbids 802.11b CCK rates)
        f.append(contentsOf: [0x01, 0x08, 0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C])

        // DS Parameter Set (2.4 GHz channels only)
        if channel <= 14 {
            f.append(contentsOf: [0x03, 0x01, channel])
        }

        // P2P IE (OUI 50:6F:9A:09): Capability + Listen Channel (reg class 81 for 2.4G, 124 for 5G UNII-3, 115 for UNII-1)
        let regClass: UInt8 = channel <= 14 ? 81 : (channel >= 149 ? 124 : 115)
        let p2pPayload: [UInt8] = [
            0x50, 0x6F, 0x9A, 0x09,
            0x02, 0x02, 0x00, 0x25, 0x00,
            0x06, 0x05, 0x00, 0x55, 0x53, 0x04, regClass, channel
        ]
        f.append(0xDD)
        f.append(UInt8(p2pPayload.count))
        f.append(contentsOf: p2pPayload)

        // WFD Source IE (OUI 50:6F:9A:0A)
        f.append(contentsOf: buildWFDSourceIE())
        return f
    }

    /// Parse an 802.11 Probe Response / Beacon containing WFA P2P or WFD IEs.
    static func parseDiscoveredPeer(frame: [UInt8], channel: UInt32, rssi: Int32) -> DiscoveredP2PPeer? {
        guard frame.count >= 36 else { return nil }
        let fc0 = frame[0]
        let type = fc0 & 0x0C
        let subtype = fc0 & 0xF0
        guard type == 0x00, (subtype == 0x50 || subtype == 0x80) else { return nil } // Probe Resp or Beacon

        let mac = String(format: "%02x:%02x:%02x:%02x:%02x:%02x",
                         frame[10], frame[11], frame[12], frame[13], frame[14], frame[15])
        var ssid = ""
        var deviceName = ""
        var sawP2P = false
        var isWFDSink = false
        var wfdPort: UInt16 = 0

        var off = 36
        while off + 2 <= frame.count {
            let eid = frame[off]
            let elen = Int(frame[off + 1])
            if off + 2 + elen > frame.count { break }
            let valStart = off + 2
            if eid == 0x00, elen > 0 {
                ssid = String(bytes: frame[valStart..<(valStart + elen)], encoding: .utf8) ?? ""
            } else if eid == 0xDD, elen >= 4,
                      frame[valStart] == 0x50, frame[valStart + 1] == 0x6F, frame[valStart + 2] == 0x9A {
                let ouiType = frame[valStart + 3]
                if ouiType == 0x09 {
                    sawP2P = true
                    // Parse P2P attributes looking for Device Info (ID 0x0D)
                    var p = valStart + 4
                    let pEnd = valStart + elen
                    while p + 3 <= pEnd {
                        let attrId = frame[p]
                        let attrLen = Int(frame[p + 1]) | (Int(frame[p + 2]) << 8)
                        if p + 3 + attrLen > pEnd { break }
                        if attrId == 0x0D, attrLen >= 21 {
                            // DevAddr(6)+CfgMethods(2)+PriDevType(8)+NumSec(1)+Sec(8*N)+DevNameTLV(type 0x1011, len 2 BE, name)
                            let numSec = Int(frame[p + 3 + 16])
                            let nameOff = p + 3 + 17 + numSec * 8
                            if nameOff + 4 <= p + 3 + attrLen,
                               frame[nameOff] == 0x10, frame[nameOff + 1] == 0x11 {
                                let nLen = (Int(frame[nameOff + 2]) << 8) | Int(frame[nameOff + 3])
                                if nameOff + 4 + nLen <= p + 3 + attrLen {
                                    deviceName = String(bytes: frame[(nameOff + 4)..<(nameOff + 4 + nLen)], encoding: .utf8) ?? ""
                                }
                            }
                        }
                        p += 3 + attrLen
                    }
                } else if ouiType == 0x0A {
                    sawP2P = true
                    var w = valStart + 4
                    let wEnd = valStart + elen
                    while w + 3 <= wEnd {
                        let subId = frame[w]
                        let subLen = (Int(frame[w + 1]) << 8) | Int(frame[w + 2])
                        if w + 3 + subLen > wEnd { break }
                        if subId == 0x00, subLen >= 6 {
                            let devInfo = (UInt16(frame[w + 3]) << 8) | UInt16(frame[w + 4])
                            let role = devInfo & 0x0003
                            if role == 1 || role == 3 { isWFDSink = true }
                            wfdPort = (UInt16(frame[w + 5]) << 8) | UInt16(frame[w + 6])
                        }
                        w += 3 + subLen
                    }
                }
            } else if eid == 0xDD, elen >= 4,
                      frame[valStart] == 0x00, frame[valStart + 1] == 0x50, frame[valStart + 2] == 0xF2, frame[valStart + 3] == 0x04 {
                // WPS IE: look for Device Name (0x1011) if P2P attr didn't provide it
                if deviceName.isEmpty {
                    var w = valStart + 4
                    let wEnd = valStart + elen
                    while w + 4 <= wEnd {
                        let t = (UInt16(frame[w]) << 8) | UInt16(frame[w + 1])
                        let l = Int((UInt16(frame[w + 2]) << 8) | UInt16(frame[w + 3]))
                        if w + 4 + l > wEnd { break }
                        if t == 0x1011 {
                            deviceName = String(bytes: frame[(w + 4)..<(w + 4 + l)], encoding: .utf8) ?? ""
                            break
                        }
                        w += 4 + l
                    }
                }
            }
            off += 2 + elen
        }

        guard sawP2P else { return nil }
        return DiscoveredP2PPeer(mac: mac, ssid: ssid, deviceName: deviceName,
                                 isWFDSink: isWFDSink, wfdRtspPort: wfdPort,
                                 channel: channel, rssi: rssi)
    }
}
