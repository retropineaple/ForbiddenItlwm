import Foundation

// Full Wi-Fi Direct (P2P) Client + WSC 2.0 (WPS-PBC) + IEEE 802.11i WPA2-PSK 4-Way Handshake
// tailored for LG webOS Miracast Sink (43LM6300PSB, go_intent=15) over ItlP2PService.

struct P2PGroupInfo {
    var goBSSID: [UInt8]      // GO's P2P Interface Address (BSSID)
    var goDevAddr: [UInt8]    // GO's P2P Device Address
    var ssid: String          // e.g. "DIRECT-xx-webOS TV"
    var operChannel: UInt32   // e.g. 149 (matches en0 -> shared_phy0=1!)
}

struct P2PPersistentPeer: Codable {
    let targetMAC: String     // e.g. "02:11:22:33:44:55"
    let goDevAddr: String     // GO's P2P Device Address
    let goBSSID: String       // Last GO BSSID
    let ssid: String          // Persistent group SSID (e.g. "DIRECT-xx-[LG] webOS TV")
    let pmkHex: String        // 32-byte WPA2-PSK PMK as 64 hex chars
    let operChannel: UInt32   // Last negotiated operating channel
}

enum P2PPersistentPeerStore {
    static let storePath = "/var/db/forbidden_miracast_peers.json"

    static func load(targetMAC: String) -> P2PPersistentPeer? {
        guard let data = try? Data(contentsOf: URL(fileURLWithPath: storePath)),
              let dict = try? JSONDecoder().decode([String: P2PPersistentPeer].self, from: data) else {
            return nil
        }
        return dict[targetMAC.lowercased()]
    }

    static func save(_ peer: P2PPersistentPeer) {
        var dict: [String: P2PPersistentPeer] = [:]
        if let data = try? Data(contentsOf: URL(fileURLWithPath: storePath)),
           let existing = try? JSONDecoder().decode([String: P2PPersistentPeer].self, from: data) {
            dict = existing
        }
        dict[peer.targetMAC.lowercased()] = peer
        if let encoded = try? JSONEncoder().encode(dict) {
            try? encoded.write(to: URL(fileURLWithPath: storePath), options: .atomic)
            chmod(storePath, 0o600)
        }
    }

    static func remove(targetMAC: String) {
        guard let data = try? Data(contentsOf: URL(fileURLWithPath: storePath)),
              var dict = try? JSONDecoder().decode([String: P2PPersistentPeer].self, from: data) else {
            return
        }
        dict.removeValue(forKey: targetMAC.lowercased())
        if let encoded = try? JSONEncoder().encode(dict) {
            try? encoded.write(to: URL(fileURLWithPath: storePath), options: .atomic)
        }
    }

    static func hexToBytes(_ hex: String) -> [UInt8]? {
        guard hex.count % 2 == 0 else { return nil }
        var out: [UInt8] = []
        out.reserveCapacity(hex.count / 2)
        var idx = hex.startIndex
        while idx < hex.endIndex {
            let next = hex.index(idx, offsetBy: 2)
            guard let b = UInt8(hex[idx..<next], radix: 16) else { return nil }
            out.append(b)
            idx = next
        }
        return out
    }

    static func bytesToHex(_ bytes: [UInt8]) -> String {
        bytes.map { String(format: "%02x", $0) }.joined()
    }
}

struct P2PConnectionResult {
    let group: P2PGroupInfo
    let pmk: [UInt8]
    let ptkTK: [UInt8]
    let gtk: [UInt8]
    let gtkIndex: UInt8
    let assignedClientIP: [UInt8]? // Optional WFA P2P KDE IP from EAPOL M3
    let assignedMask: [UInt8]?
    let assignedGOIP: [UInt8]?
}

final class P2PHandshakeManager {
    let client: KernelP2PClient
    let p2pMAC: [UInt8]
    let en0Channel: UInt32
    private var txSeq: UInt16 = 1

    // Standard WPA2-PSK CCMP RSN IE (22 bytes total: tag 0x30, len 20, payload)
    static let rsnIE: [UInt8] = [
        0x30, 0x14,
        0x01, 0x00,             // RSN Version 1
        0x00, 0x0F, 0xAC, 0x04, // Group Cipher: CCMP-128
        0x01, 0x00,             // Pairwise Cipher Count: 1
        0x00, 0x0F, 0xAC, 0x04, // Pairwise Cipher: CCMP-128
        0x01, 0x00,             // AKM Count: 1
        0x00, 0x0F, 0xAC, 0x02, // AKM: PSK
        0x00, 0x00              // RSN Capabilities
    ]

    // HT Capabilities IE (20 MHz, MCS 0..7) so LG GO permits HT MCS 5 (52 Mbps) data rate
    static let htCapsIE: [UInt8] = [
        0x2D, 0x1A,
        0x2C, 0x01,             // HT Caps Info: 20MHz, Short GI 20, Rx STBC 1
        0x1B,                   // A-MPDU params: max 64k, 8us
        0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // MCS 0..7
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00,                         // rest of MCS set
        0x00, 0x00,             // HT Ext Caps
        0x00, 0x00, 0x00, 0x00, // TxBF
        0x00                    // ASEL
    ]

    init(client: KernelP2PClient, p2pMAC: [UInt8], en0Channel: UInt32) {
        self.client = client
        self.p2pMAC = p2pMAC
        self.en0Channel = en0Channel
    }

    private func nextSeqBytes() -> [UInt8] {
        let s = (txSeq & 0x0FFF) << 4
        txSeq &+= 1
        return [UInt8(s & 0xFF), UInt8((s >> 8) & 0xFF)]
    }

    static func parseMAC(_ str: String) -> [UInt8]? {
        let parts = str.split(separator: ":")
        guard parts.count == 6 else { return nil }
        let bytes = parts.compactMap { UInt8($0, radix: 16) }
        return bytes.count == 6 ? bytes : nil
    }

    static func formatMAC(_ b: [UInt8]) -> String {
        guard b.count >= 6 else { return "00:00:00:00:00:00" }
        return String(format: "%02x:%02x:%02x:%02x:%02x:%02x", b[0], b[1], b[2], b[3], b[4], b[5])
    }

    // MARK: - Helper Builders (P2P / WPS / WFD TLVs)

    static func p2pAttr(_ id: UInt8, _ val: [UInt8]) -> [UInt8] {
        var out: [UInt8] = [id, UInt8(val.count & 0xFF), UInt8((val.count >> 8) & 0xFF)]
        out.append(contentsOf: val)
        return out
    }

    static func wpsTLV(_ type: UInt16, _ val: [UInt8]) -> [UInt8] {
        var out: [UInt8] = [
            UInt8((type >> 8) & 0xFF), UInt8(type & 0xFF),
            UInt8((val.count >> 8) & 0xFF), UInt8(val.count & 0xFF)
        ]
        out.append(contentsOf: val)
        return out
    }

    static func vendorIE(oui: [UInt8], payload: [UInt8]) -> [UInt8] {
        // Splits into multiple 0xDD IEs if payload + 4 > 255
        var full: [UInt8] = []
        var off = 0
        let maxChunk = 255 - oui.count
        while off < payload.count {
            let chunkLen = min(maxChunk, payload.count - off)
            full.append(0xDD)
            full.append(UInt8(oui.count + chunkLen))
            full.append(contentsOf: oui)
            full.append(contentsOf: payload[off..<(off + chunkLen)])
            off += chunkLen
        }
        return full
    }

    static func regClassForChannel(_ ch: UInt8) -> UInt8 {
        if ch >= 1 && ch <= 11 { return 81 }
        if ch >= 36 && ch <= 48 { return 115 }
        if ch >= 149 && ch <= 165 { return 124 }
        return 81
    }

    func buildP2PDeviceInfoAttr(devName: String = "MacBook Pro") -> [UInt8] {
        var v: [UInt8] = []
        v.append(contentsOf: p2pMAC)           // P2P Device Address (6)
        v.append(contentsOf: [0x00, 0x80])     // Config Methods: PushButton (0x0080)
        // Primary Device Type: Computer / PC (1-0050F204-1)
        v.append(contentsOf: [0x00, 0x01, 0x00, 0x50, 0xF2, 0x04, 0x00, 0x01])
        v.append(0x00)                         // Number of Secondary Device Types: 0
        v.append(contentsOf: Self.wpsTLV(0x1011, Array(devName.utf8))) // Device Name
        return Self.p2pAttr(0x0D, v)
    }

    func buildChannelListAttr(preferCh: UInt8) -> [UInt8] {
        var v: [UInt8] = [0x55, 0x53, 0x04] // Country "US\x04"
        // Include 5 GHz UNII-3 first if en0 is on 149..161 so LG TV aligns to en0_ch (zero off-channel!)
        if preferCh >= 149 && preferCh <= 165 {
            v.append(contentsOf: [124, 4, 149, 153, 157, 161])
        } else if preferCh >= 36 && preferCh <= 48 {
            v.append(contentsOf: [115, 4, 36, 40, 44, 48])
        }
        // Always also include 5G UNII-3, UNII-1, and 2.4G social channels for compatibility
        if !(preferCh >= 149 && preferCh <= 165) {
            v.append(contentsOf: [124, 4, 149, 153, 157, 161])
        }
        v.append(contentsOf: [81, 11, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11])
        return Self.p2pAttr(0x0B, v)
    }

    func buildOperatingChannelAttr(_ ch: UInt8) -> [UInt8] {
        return Self.p2pAttr(0x11, [0x55, 0x53, 0x04, Self.regClassForChannel(ch), ch])
    }

    func buildListenChannelAttr(_ ch: UInt8) -> [UInt8] {
        return Self.p2pAttr(0x06, [0x55, 0x53, 0x04, Self.regClassForChannel(ch), ch])
    }

    func buildPublicActionFrame(da: [UInt8], bssid: [UInt8], subtype: UInt8, dialogToken: UInt8, ies: [UInt8]) -> [UInt8] {
        var f: [UInt8] = [0xD0, 0x00, 0x00, 0x00] // Action frame
        f.append(contentsOf: da)
        f.append(contentsOf: p2pMAC)
        f.append(contentsOf: bssid)
        f.append(contentsOf: nextSeqBytes())
        // Public Action (0x04), Vendor Specific (0x09), WFA P2P OUI (50:6F:9A:09), subtype, dialogToken
        f.append(contentsOf: [0x04, 0x09, 0x50, 0x6F, 0x9A, 0x09, subtype, dialogToken])
        f.append(contentsOf: ies)
        return f
    }

    // MARK: - Step 3.1: Provision Discovery + GO Negotiation (go_intent=0)

    func buildProvisionDiscoveryReq(targetMAC: [UInt8], dialogToken: UInt8) -> [UInt8] {
        var p2p: [UInt8] = []
        p2p.append(contentsOf: Self.p2pAttr(0x02, [0x25, 0x00])) // P2P Capability
        p2p.append(contentsOf: buildP2PDeviceInfoAttr())

        var wps: [UInt8] = []
        wps.append(contentsOf: Self.wpsTLV(0x104A, [0x10]))       // Version 1.0
        wps.append(contentsOf: Self.wpsTLV(0x1008, [0x00, 0x80])) // Config Methods: PushButton
        wps.append(contentsOf: Self.wpsTLV(0x1049, [0x00, 0x37, 0x2A, 0x00, 0x01, 0x20])) // WFA Version2

        var ies: [UInt8] = []
        ies.append(contentsOf: Self.vendorIE(oui: [0x50, 0x6F, 0x9A, 0x09], payload: p2p))
        ies.append(contentsOf: Self.vendorIE(oui: [0x00, 0x50, 0xF2, 0x04], payload: wps))
        ies.append(contentsOf: KernelP2PClient.buildWFDSourceIE())
        return buildPublicActionFrame(da: targetMAC, bssid: targetMAC, subtype: 0x07, dialogToken: dialogToken, ies: ies)
    }

    func buildGONegReq(targetMAC: [UInt8], dialogToken: UInt8, listenCh: UInt8, preferOperCh: UInt8) -> [UInt8] {
        var p2p: [UInt8] = []
        p2p.append(contentsOf: Self.p2pAttr(0x02, [0x25, 0x02]))   // P2P Capability (bit 1 of group_cap = Persistent P2P Group)
        p2p.append(contentsOf: Self.p2pAttr(0x04, [0x00]))         // GO Intent = 0, Tie Breaker = 0 (TV is 15 -> TV becomes GO!)
        p2p.append(contentsOf: Self.p2pAttr(0x05, [0x64, 0x64]))   // Config Timeout: GO=1s, Client=1s
        p2p.append(contentsOf: buildListenChannelAttr(listenCh))
        p2p.append(contentsOf: Self.p2pAttr(0x09, p2pMAC))         // Intended P2P Interface Address
        p2p.append(contentsOf: buildChannelListAttr(preferCh: preferOperCh))
        p2p.append(contentsOf: buildP2PDeviceInfoAttr())
        p2p.append(contentsOf: buildOperatingChannelAttr(preferOperCh))

        var wps: [UInt8] = []
        wps.append(contentsOf: Self.wpsTLV(0x104A, [0x10]))       // Version 1.0
        wps.append(contentsOf: Self.wpsTLV(0x1012, [0x00, 0x04])) // Device Password ID: PushButton (0x0004)
        wps.append(contentsOf: Self.wpsTLV(0x1049, [0x00, 0x37, 0x2A, 0x00, 0x01, 0x20])) // WFA Version2

        var ies: [UInt8] = []
        ies.append(contentsOf: Self.vendorIE(oui: [0x50, 0x6F, 0x9A, 0x09], payload: p2p))
        ies.append(contentsOf: Self.vendorIE(oui: [0x00, 0x50, 0xF2, 0x04], payload: wps))
        ies.append(contentsOf: KernelP2PClient.buildWFDSourceIE())
        return buildPublicActionFrame(da: targetMAC, bssid: targetMAC, subtype: 0x00, dialogToken: dialogToken, ies: ies)
    }

    func buildGONegResp(targetMAC: [UInt8], dialogToken: UInt8, preferOperCh: UInt8) -> [UInt8] {
        var p2p: [UInt8] = []
        p2p.append(contentsOf: Self.p2pAttr(0x00, [0x00]))         // Status: Success
        p2p.append(contentsOf: Self.p2pAttr(0x02, [0x25, 0x02]))   // P2P Capability (Persistent P2P Group)
        p2p.append(contentsOf: Self.p2pAttr(0x04, [0x00]))         // GO Intent = 0 (TV is GO!)
        p2p.append(contentsOf: Self.p2pAttr(0x05, [0x64, 0x64]))   // Config Timeout
        p2p.append(contentsOf: buildOperatingChannelAttr(preferOperCh))
        p2p.append(contentsOf: Self.p2pAttr(0x09, p2pMAC))         // Intended P2P Interface Address
        p2p.append(contentsOf: buildChannelListAttr(preferCh: preferOperCh))
        p2p.append(contentsOf: buildP2PDeviceInfoAttr())

        var wps: [UInt8] = []
        wps.append(contentsOf: Self.wpsTLV(0x104A, [0x10]))
        wps.append(contentsOf: Self.wpsTLV(0x1012, [0x00, 0x04]))
        wps.append(contentsOf: Self.wpsTLV(0x1049, [0x00, 0x37, 0x2A, 0x00, 0x01, 0x20]))

        var ies: [UInt8] = []
        ies.append(contentsOf: Self.vendorIE(oui: [0x50, 0x6F, 0x9A, 0x09], payload: p2p))
        ies.append(contentsOf: Self.vendorIE(oui: [0x00, 0x50, 0xF2, 0x04], payload: wps))
        ies.append(contentsOf: KernelP2PClient.buildWFDSourceIE())
        return buildPublicActionFrame(da: targetMAC, bssid: targetMAC, subtype: 0x01, dialogToken: dialogToken, ies: ies)
    }

    func buildGONegConf(targetMAC: [UInt8], dialogToken: UInt8, operCh: UInt8, goDevAddr: [UInt8], ssid: String) -> [UInt8] {
        var p2p: [UInt8] = []
        p2p.append(contentsOf: Self.p2pAttr(0x00, [0x00])) // Status: Success
        p2p.append(contentsOf: Self.p2pAttr(0x02, [0x25, 0x02])) // P2P Capability (Persistent P2P Group)
        p2p.append(contentsOf: buildOperatingChannelAttr(operCh))
        p2p.append(contentsOf: buildChannelListAttr(preferCh: operCh))
        var groupID = goDevAddr
        groupID.append(contentsOf: Array(ssid.utf8))
        p2p.append(contentsOf: Self.p2pAttr(0x0F, groupID)) // P2P Group ID

        var ies: [UInt8] = []
        ies.append(contentsOf: Self.vendorIE(oui: [0x50, 0x6F, 0x9A, 0x09], payload: p2p))
        ies.append(contentsOf: KernelP2PClient.buildWFDSourceIE())
        return buildPublicActionFrame(da: targetMAC, bssid: targetMAC, subtype: 0x02, dialogToken: dialogToken, ies: ies)
    }

    /// Wi-Fi Direct Spec Table 67: P2P Invitation Request (subtype 0x03) to reinvoke a Persistent Group
    /// without repeating WPS-PBC or prompting the user on TV!
    func buildInvitationReq(targetMAC: [UInt8], dialogToken: UInt8, goDevAddr: [UInt8], ssid: String, preferOperCh: UInt8) -> [UInt8] {
        var p2p: [UInt8] = []
        p2p.append(contentsOf: Self.p2pAttr(0x05, [0x64, 0x64]))   // Configuration Timeout: GO=1s, Client=1s
        p2p.append(contentsOf: Self.p2pAttr(0x12, [0x01]))         // Invitation Flags: bit 0 = 1 (Reinvoke Persistent Group)
        p2p.append(contentsOf: buildOperatingChannelAttr(preferOperCh))
        p2p.append(contentsOf: buildChannelListAttr(preferCh: preferOperCh))
        var groupID = goDevAddr
        groupID.append(contentsOf: Array(ssid.utf8))
        p2p.append(contentsOf: Self.p2pAttr(0x0F, groupID))        // P2P Group ID (GO Dev Addr + SSID)
        p2p.append(contentsOf: buildP2PDeviceInfoAttr())

        var ies: [UInt8] = []
        ies.append(contentsOf: Self.vendorIE(oui: [0x50, 0x6F, 0x9A, 0x09], payload: p2p))
        ies.append(contentsOf: KernelP2PClient.buildWFDSourceIE())
        return buildPublicActionFrame(da: targetMAC, bssid: targetMAC, subtype: 0x03, dialogToken: dialogToken, ies: ies)
    }

    /// Attempt fast reconnect to a previously saved Persistent P2P group (~1.5s, skips WPS-PBC!).
    /// Returns updated P2PGroupInfo on success, or nil to fall back cleanly to normal GO-Neg + WPS-PBC.
    func performPersistentInvitation(peer: P2PPersistentPeer, listenChannel: UInt32 = 11, timeoutSec: Double = 4.0, shouldCancel: () -> Bool = { false }) -> P2PGroupInfo? {
        if shouldCancel() { return nil }
        guard let targetMAC = Self.parseMAC(peer.targetMAC),
              let goDevAddr = Self.parseMAC(peer.goDevAddr),
              let savedBSSID = Self.parseMAC(peer.goBSSID) else { return nil }

        let activeCh = locatePeerChannel(targetMAC: targetMAC, preferredCh: listenChannel, shouldCancel: shouldCancel) ?? listenChannel
        if shouldCancel() { return nil }
        guard client.setMode(kItlP2PModeDiscover, channel: activeCh, dwellMs: 2500) != nil else {
            return nil
        }

        let preferOperCh: UInt8 = (en0Channel >= 36 && en0Channel <= 165) ? UInt8(en0Channel) : 149
        while client.rxMgmt() != nil {}

        print("[P2P-Persist] Sending Persistent Invitation Req for \"\(peer.ssid)\" to \(peer.targetMAC) on ch \(activeCh) (prefer_ch=\(preferOperCh))...")
        let deadline = Date().addingTimeInterval(timeoutSec)
        var lastTx = Date.distantPast
        var dialogToken: UInt8 = 1

        while Date() < deadline {
            if shouldCancel() {
                print("[P2P-Persist] Cancelled.")
                return nil
            }
            if Date().timeIntervalSince(lastTx) >= 0.55 {
                let req = buildInvitationReq(targetMAC: targetMAC, dialogToken: dialogToken, goDevAddr: goDevAddr, ssid: peer.ssid, preferOperCh: preferOperCh)
                _ = client.txMgmt(req, channel: activeCh)
                dialogToken = dialogToken == 255 ? 1 : dialogToken + 1
                lastTx = Date()
            }
            while let rx = client.rxMgmt() {
                let b = rx.bytes
                guard b.count >= 32, (b[0] & 0xFC) == 0xD0, Array(b[10..<16]) == targetMAC,
                      b[24] == 0x04, b[25] == 0x09,
                      b[26] == 0x50, b[27] == 0x6F, b[28] == 0x9A, b[29] == 0x09,
                      b[30] == 0x04 else { continue } // Invitation Response (0x04)

                let attrs = Self.parseP2PAttributes(frame: b, ieOffset: 32)
                let status = attrs[0x00]?.first ?? 0xFF
                if status == 0x00 {
                    let operCh = UInt32(attrs[0x11]?.last ?? preferOperCh)
                    let goBSSID = (attrs[0x07]?.count == 6) ? attrs[0x07]! : savedBSSID
                    print("[P2P-Persist] Invitation ACCEPTED! Fast reconnect to \"\(peer.ssid)\" go_bssid=\(Self.formatMAC(goBSSID)) oper_ch=\(operCh) (skipping WPS-PBC!)")
                    return P2PGroupInfo(goBSSID: goBSSID, goDevAddr: goDevAddr, ssid: peer.ssid, operChannel: operCh)
                } else if status == 0x08 {
                    print("[P2P-Persist] TV replied status=8 (Unknown P2P Group) -> clearing stale entry and falling back to GO-Neg...")
                    P2PPersistentPeerStore.remove(targetMAC: peer.targetMAC)
                    return nil
                } else if status == 0x01 {
                    print("[P2P-Persist] TV replied status=1 (waiting for Accept on TV)...")
                } else {
                    print("[P2P-Persist] TV replied Invitation status=\(status) -> falling back to GO-Neg...")
                    return nil
                }
            }
            usleep(10_000)
        }
        print("[P2P-Persist] Invitation timed out -> falling back cleanly to GO-Neg + WPS-PBC...")
        return nil
    }

    /// Extract concatenated P2P attributes from all 0xDD (50:6F:9A:09) IEs starting at `ieOffset`.
    static func parseP2PAttributes(frame: [UInt8], ieOffset: Int) -> [UInt8: [UInt8]] {
        var p2pConcat: [UInt8] = []
        var off = ieOffset
        while off + 2 <= frame.count {
            let eid = frame[off]
            let elen = Int(frame[off + 1])
            if off + 2 + elen > frame.count { break }
            if eid == 0xDD, elen >= 4,
               frame[off + 2] == 0x50, frame[off + 3] == 0x6F, frame[off + 4] == 0x9A, frame[off + 5] == 0x09 {
                p2pConcat.append(contentsOf: frame[(off + 6)..<(off + 2 + elen)])
            }
            off += 2 + elen
        }
        var attrs: [UInt8: [UInt8]] = [:]
        var p = 0
        while p + 3 <= p2pConcat.count {
            let id = p2pConcat[p]
            let len = Int(p2pConcat[p + 1]) | (Int(p2pConcat[p + 2]) << 8)
            if p + 3 + len > p2pConcat.count { break }
            attrs[id] = Array(p2pConcat[(p + 3)..<(p + 3 + len)])
            p += 3 + len
        }
        return attrs
    }

    /// Probe candidate channels (en0_ch first, then 11, 6, 1) until targetMAC responds to our P2P Probe Request.
    func locatePeerChannel(targetMAC: [UInt8], preferredCh: UInt32, shouldCancel: () -> Bool = { false }) -> UInt32? {
        if shouldCancel() { return nil }
        var candidates: [UInt32] = []
        if en0Channel > 0 { candidates.append(en0Channel) }
        for c: UInt32 in [preferredCh, 11, 6, 1] {
            if c > 0 && !candidates.contains(c) { candidates.append(c) }
        }
        print("[GO-Neg] Scanning for \(Self.formatMAC(targetMAC)) across channels \(candidates)...")

        for round in 1...2 {
            for ch in candidates {
                if shouldCancel() { return nil }
                guard let st = client.setMode(kItlP2PModeDiscover, channel: ch, dwellMs: 1800) else { continue }
                while client.rxMgmt() != nil {}
                let probe = KernelP2PClient.buildP2PProbeRequest(srcMAC: p2pMAC, channel: UInt8(ch & 0xFF))
                let until = Date().addingTimeInterval(round == 1 ? 1.4 : 2.0)
                var lastTx = Date.distantPast
                while Date() < until {
                    if shouldCancel() { return nil }
                    if Date().timeIntervalSince(lastTx) >= 0.18 {
                        if !client.txMgmt(probe, channel: ch) {
                            let err = client.getStatus()?.fw_last_error ?? 0
                            print("[GO-Neg] WARNING: txMgmt(ProbeReq) failed on ch \(ch) fw_err=0x\(String(err, radix: 16))")
                        }
                        lastTx = Date()
                    }
                    while let rx = client.rxMgmt() {
                        let b = rx.bytes
                        if b.count >= 36, Array(b[10..<16]) == targetMAC {
                            print("[GO-Neg] LOCATED target \(Self.formatMAC(targetMAC)) on ch \(ch) (shared_phy0=\(st.shared_phy0) rssi=\(rx.rssi))!")
                            return ch
                        }
                    }
                    usleep(10_000)
                }
            }
        }
        return nil
    }

    func performGONegotiation(targetMAC: [UInt8], listenChannel: UInt32 = 11, timeoutSec: Double = 35.0, shouldCancel: () -> Bool = { false }) -> P2PGroupInfo? {
        if shouldCancel() { return nil }
        let activeCh = locatePeerChannel(targetMAC: targetMAC, preferredCh: listenChannel, shouldCancel: shouldCancel) ?? listenChannel
        if shouldCancel() { return nil }
        guard client.setMode(kItlP2PModeDiscover, channel: activeCh, dwellMs: 2500) != nil else {
            print("[GO-Neg] Failed to enter Discover mode on ch \(activeCh)")
            return nil
        }

        let preferOperCh: UInt8 = (en0Channel >= 36 && en0Channel <= 165) ? UInt8(en0Channel) : 149
        let listenCh8 = UInt8(activeCh & 0xFF)
        var dialogToken: UInt8 = 1

        // Drain stale RX frames
        while client.rxMgmt() != nil {}

        // 1. Send Provision Discovery Request (PBC) on the discovered channel
        let probe = KernelP2PClient.buildP2PProbeRequest(srcMAC: p2pMAC, channel: listenCh8)
        let provReq = buildProvisionDiscoveryReq(targetMAC: targetMAC, dialogToken: dialogToken)
        print("[GO-Neg] Sending Provision Discovery (PBC) to \(Self.formatMAC(targetMAC)) on ch \(activeCh)...")
        _ = client.txMgmt(provReq, channel: activeCh)
        dialogToken &+= 1

        // Wait briefly (up to 1.2s) for Provision Discovery Response
        let pdEnd = Date().addingTimeInterval(1.2)
        var gotPDResp = false
        while Date() < pdEnd {
            if shouldCancel() {
                print("[GO-Neg] Cancelled.")
                return nil
            }
            if let rx = client.rxMgmt(), rx.bytes.count >= 32 {
                let b = rx.bytes
                if (b[0] & 0xFC) == 0xD0, Array(b[10..<16]) == targetMAC,
                   b[24] == 0x04, b[25] == 0x09, b[26] == 0x50, b[27] == 0x6F, b[28] == 0x9A, b[29] == 0x09 {
                    if b[30] == 0x08 {
                        print("[GO-Neg] Provision Discovery Response received from LG TV!")
                        gotPDResp = true
                        break
                    }
                }
            }
            usleep(10_000)
        }
        if !gotPDResp {
            print("[GO-Neg] No Provision Discovery Resp yet — proceeding directly with GO Negotiation Request on ch \(activeCh)...")
        }

        // 2. GO Negotiation loop (handles TV status=1 "waiting for Accept on TV remote" AND incoming GO-Neg Req from TV!)
        let deadline = Date().addingTimeInterval(timeoutSec)
        var lastSend = Date.distantPast
        var lastDwell = Date()
        var toldUserToAccept = false
        var attempt = 0

        while Date() < deadline {
            if shouldCancel() {
                print("[GO-Neg] Cancelled.")
                return nil
            }
            let now = Date()
            if now.timeIntervalSince(lastDwell) >= 1.8 {
                _ = client.setMode(kItlP2PModeDiscover, channel: activeCh, dwellMs: 2500)
                lastDwell = now
            }
            if now.timeIntervalSince(lastSend) >= 0.65 {
                attempt += 1
                if attempt % 3 == 0 {
                    _ = client.txMgmt(probe, channel: activeCh)
                }
                let req = buildGONegReq(targetMAC: targetMAC, dialogToken: dialogToken, listenCh: listenCh8, preferOperCh: preferOperCh)
                if !client.txMgmt(req, channel: activeCh) {
                    let err = client.getStatus()?.fw_last_error ?? 0
                    print("[GO-Neg] WARNING: txMgmt(GONegReq) failed fw_err=0x\(String(err, radix: 16))")
                } else if !toldUserToAccept {
                    print("[GO-Neg] Sent GO Neg Request (ch=\(activeCh), go_intent=0, prefer_ch=\(preferOperCh), token=\(dialogToken))...")
                }
                dialogToken = dialogToken == 255 ? 1 : dialogToken + 1
                lastSend = now
            }

            while let rx = client.rxMgmt() {
                let b = rx.bytes
                guard b.count >= 32, (b[0] & 0xFC) == 0xD0 else { continue }
                guard Array(b[10..<16]) == targetMAC else { continue }
                guard b[24] == 0x04, b[25] == 0x09,
                      b[26] == 0x50, b[27] == 0x6F, b[28] == 0x9A, b[29] == 0x09 else { continue }

                let subtype = b[30]
                let rxToken = b[31]
                let attrs = Self.parseP2PAttributes(frame: b, ieOffset: 32)

                if subtype == 0x01 {
                    // GO Negotiation Response from TV
                    let status = attrs[0x00]?.first ?? 0xFF
                    if status == 0x01 {
                        if !toldUserToAccept {
                            print("[GO-Neg] LG TV replied status=1 (Information unavailable — CLICK 'ACEITAR' on TV screen if prompted!)")
                            toldUserToAccept = true
                        }
                        continue
                    }
                    guard status == 0x00 else {
                        print("[GO-Neg] TV GO Neg Response status=\(status) — retrying...")
                        continue
                    }

                    let operCh = UInt32(attrs[0x11]?.last ?? preferOperCh)
                    let goBSSID = (attrs[0x09]?.count == 6) ? attrs[0x09]! : targetMAC
                    var goDevAddr = targetMAC
                    var ssid = ""
                    if let gid = attrs[0x0F], gid.count >= 6 {
                        goDevAddr = Array(gid[0..<6])
                        ssid = String(bytes: gid[6...], encoding: .utf8) ?? ""
                    }
                    let tvIntent = (attrs[0x04]?.first ?? 30) >> 1
                    print("[GO-Neg] SUCCESS! TV GO Neg Response: status=0 tv_intent=\(tvIntent) oper_ch=\(operCh) go_bssid=\(Self.formatMAC(goBSSID)) ssid=\"\(ssid)\"")

                    // Send GO Negotiation Confirmation (send twice 40ms apart for rock-solid RF delivery)
                    let conf = buildGONegConf(targetMAC: targetMAC, dialogToken: rxToken, operCh: UInt8(operCh), goDevAddr: goDevAddr, ssid: ssid)
                    _ = client.txMgmt(conf, channel: activeCh)
                    usleep(40_000)
                    _ = client.txMgmt(conf, channel: activeCh)
                    print("[GO-Neg] Sent GO Negotiation Confirmation -> TV starting GO AP on ch \(operCh)!")
                    return P2PGroupInfo(goBSSID: goBSSID, goDevAddr: goDevAddr, ssid: ssid, operChannel: operCh)
                } else if subtype == 0x00 {
                    // TV initiated GO Negotiation Request after user clicked Accept!
                    let operCh = UInt32(attrs[0x11]?.last ?? preferOperCh)
                    let goBSSID = (attrs[0x09]?.count == 6) ? attrs[0x09]! : targetMAC
                    let tvIntent = (attrs[0x04]?.first ?? 30) >> 1
                    print("[GO-Neg] Received incoming GO Neg Request from TV (tv_intent=\(tvIntent), oper_ch=\(operCh)) -> replying with GO Neg Response (intent=0)!")
                    let resp = buildGONegResp(targetMAC: targetMAC, dialogToken: rxToken, preferOperCh: UInt8(operCh))
                    _ = client.txMgmt(resp, channel: activeCh)

                    // Wait up to 4s for TV's GO Negotiation Confirmation
                    let confDeadline = Date().addingTimeInterval(4.0)
                    while Date() < confDeadline {
                        if shouldCancel() {
                            print("[GO-Neg] Cancelled while waiting for Confirmation.")
                            return nil
                        }
                        if let crx = client.rxMgmt(), crx.bytes.count >= 32,
                           (crx.bytes[0] & 0xFC) == 0xD0, Array(crx.bytes[10..<16]) == targetMAC,
                           crx.bytes[24] == 0x04, crx.bytes[25] == 0x09,
                           crx.bytes[26] == 0x50, crx.bytes[27] == 0x6F, crx.bytes[28] == 0x9A, crx.bytes[29] == 0x09,
                           crx.bytes[30] == 0x02 {
                            let cAttrs = Self.parseP2PAttributes(frame: crx.bytes, ieOffset: 32)
                            let cStatus = cAttrs[0x00]?.first ?? 0xFF
                            let cOperCh = UInt32(cAttrs[0x11]?.last ?? UInt8(operCh))
                            var goDevAddr = targetMAC
                            var ssid = ""
                            if let gid = cAttrs[0x0F], gid.count >= 6 {
                                goDevAddr = Array(gid[0..<6])
                                ssid = String(bytes: gid[6...], encoding: .utf8) ?? ""
                            }
                            if cStatus == 0x00 {
                                print("[GO-Neg] TV GO Neg Confirmation SUCCESS! oper_ch=\(cOperCh) go_bssid=\(Self.formatMAC(goBSSID)) ssid=\"\(ssid)\"")
                                return P2PGroupInfo(goBSSID: goBSSID, goDevAddr: goDevAddr, ssid: ssid, operChannel: cOperCh)
                            }
                        }
                        usleep(10_000)
                    }
                }
            }
            usleep(10_000)
        }
        print("[GO-Neg] Timed out waiting for LG TV GO Negotiation.")
        return nil
    }

    // MARK: - Step 3.2: 802.11 Open Authentication + Association

    func buildOpenAuthReq(bssid: [UInt8]) -> [UInt8] {
        var f: [UInt8] = [0xB0, 0x00, 0x00, 0x00]
        f.append(contentsOf: bssid)
        f.append(contentsOf: p2pMAC)
        f.append(contentsOf: bssid)
        f.append(contentsOf: nextSeqBytes())
        f.append(contentsOf: [0x00, 0x00, 0x01, 0x00, 0x00, 0x00]) // Open System, seq 1, status 0
        return f
    }

    func buildAssocReq(bssid: [UInt8], ssid: String, wpa2: Bool) -> [UInt8] {
        var f: [UInt8] = [0x00, 0x00, 0x00, 0x00] // Association Request
        f.append(contentsOf: bssid)
        f.append(contentsOf: p2pMAC)
        f.append(contentsOf: bssid)
        f.append(contentsOf: nextSeqBytes())
        // CapInfo: ESS (0x0001) + Privacy (0x0010) + ShortPreamble (0x0020) + ShortSlot (0x0400) = 0x0431
        f.append(contentsOf: [wpa2 ? 0x31 : 0x21, 0x04])
        f.append(contentsOf: [0x0A, 0x00]) // Listen Interval = 10

        // SSID IE
        let ssidBytes = Array(ssid.utf8)
        f.append(0x00)
        f.append(UInt8(ssidBytes.count))
        f.append(contentsOf: ssidBytes)

        // Supported Rates (6..54 Mbps OFDM)
        f.append(contentsOf: [0x01, 0x08, 0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C])

        // HT Capabilities IE (allows 802.11n MCS 5 = 52 Mbps)
        f.append(contentsOf: Self.htCapsIE)

        if wpa2 {
            // RSN IE (WPA2-PSK CCMP)
            f.append(contentsOf: Self.rsnIE)
        } else {
            // WPS IE for Association Request (WSC 2.0 Enrollee Open 802.1X)
            var wps: [UInt8] = []
            wps.append(contentsOf: Self.wpsTLV(0x104A, [0x10]))
            wps.append(contentsOf: Self.wpsTLV(0x103A, [0x00])) // Enrollee, Open 802.1X
            wps.append(contentsOf: Self.wpsTLV(0x1049, [0x00, 0x37, 0x2A, 0x00, 0x01, 0x20]))
            f.append(contentsOf: Self.vendorIE(oui: [0x00, 0x50, 0xF2, 0x04], payload: wps))
        }

        // P2P IE (Capability + Device Info)
        var p2p: [UInt8] = []
        p2p.append(contentsOf: Self.p2pAttr(0x02, [0x25, 0x00]))
        p2p.append(contentsOf: buildP2PDeviceInfoAttr())
        f.append(contentsOf: Self.vendorIE(oui: [0x50, 0x6F, 0x9A, 0x09], payload: p2p))

        // WFD Source IE (so LG TV immediately recognizes Miracast Source RTSP port 7236!)
        f.append(contentsOf: KernelP2PClient.buildWFDSourceIE())
        return f
    }

    func buildDirectedProbeReq(bssid: [UInt8], ssid: String) -> [UInt8] {
        var f: [UInt8] = [0x40, 0x00, 0x00, 0x00] // Probe Request
        f.append(contentsOf: bssid)
        f.append(contentsOf: p2pMAC)
        f.append(contentsOf: bssid)
        f.append(contentsOf: nextSeqBytes())
        let ssidBytes = Array(ssid.utf8)
        f.append(0x00)
        f.append(UInt8(ssidBytes.count))
        f.append(contentsOf: ssidBytes)
        f.append(contentsOf: [0x01, 0x08, 0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C])
        f.append(contentsOf: KernelP2PClient.buildWFDSourceIE())
        return f
    }

    func associateToGO(group: P2PGroupInfo, wpa2: Bool, timeoutSec: Double = 10.0, shouldCancel: () -> Bool = { false }) -> Bool {
        if shouldCancel() { return false }
        while client.rxMgmt() != nil {}
        let tag = wpa2 ? "WPA2" : "WPS"
        let initSt = client.getStatus()
        let rxStart = initSt?.rx_mgmt_count ?? 0
        let txStart = initSt?.tx_mgmt_count ?? 0

        print("[802.11-\(tag)] Waiting for GO AP (\(Self.formatMAC(group.goBSSID))) on ch \(group.operChannel)...")
        let authStart = Date()
        let authDeadline = authStart.addingTimeInterval(timeoutSec)
        var authed = false
        var lastTx = Date.distantPast
        var rxBeacons = 0
        var rxProbeResps = 0
        var rxOther = 0
        var rebindsDone = 0
        var probeCount = 0

        while Date() < authDeadline && !authed {
            if shouldCancel() {
                print("[802.11-\(tag)] Cancelled during Authentication.")
                return false
            }
            let now = Date()
            let elapsed = now.timeIntervalSince(authStart)

            // Self-heal PHY 0 binding if AWDL coex toggled right after Control Center closed!
            if (rxBeacons + rxProbeResps == 0) &&
               ((rebindsDone == 0 && elapsed >= 2.2) || (rebindsDone == 1 && elapsed >= 5.0)) {
                rebindsDone += 1
                print("[802.11-\(tag)] Zero RX from GO after \(String(format: "%.1f", elapsed))s -> refreshing kernel connectGO binding on ch \(group.operChannel) (rebind #\(rebindsDone))...")
                _ = client.connectGO(bssid: group.goBSSID, channel: group.operChannel, bandwidthMHz: 20, ssid: group.ssid)
                while client.rxMgmt() != nil {}
            }

            if now.timeIntervalSince(lastTx) >= 0.28 {
                probeCount += 1
                if probeCount % 3 == 1 && !group.ssid.isEmpty {
                    _ = client.txMgmt(buildDirectedProbeReq(bssid: group.goBSSID, ssid: group.ssid), channel: group.operChannel)
                }
                if !client.txMgmt(buildOpenAuthReq(bssid: group.goBSSID), channel: group.operChannel) {
                    let err = client.getStatus()?.fw_last_error ?? 0
                    print("[802.11-\(tag)] WARNING: txMgmt(Auth) failed fw_err=0x\(String(err, radix: 16))")
                }
                lastTx = now
            }
            while let rx = client.rxMgmt() {
                let b = rx.bytes
                guard b.count >= 26 else { continue }
                let sub = b[0] & 0xFC
                let sa = Array(b[10..<16])
                let fromTarget = (sa == group.goBSSID || sa == group.goDevAddr)
                if sub == 0xB0, b.count >= 30, fromTarget {
                    let seq = UInt16(b[26]) | (UInt16(b[27]) << 8)
                    let status = UInt16(b[28]) | (UInt16(b[29]) << 8)
                    if seq == 2 && status == 0 {
                        print("[802.11-\(tag)] Authentication SUCCESS! (beacons=\(rxBeacons) probes=\(rxProbeResps) rebinds=\(rebindsDone))")
                        authed = true
                        break
                    } else {
                        print("[802.11-\(tag)] Auth resp from \(Self.formatMAC(sa)) seq=\(seq) status=\(status)")
                    }
                } else if sub == 0x80, fromTarget {
                    rxBeacons += 1
                } else if sub == 0x50, fromTarget {
                    rxProbeResps += 1
                } else if sub == 0xC0, fromTarget {
                    let reason = UInt16(b[24]) | (UInt16(b[25]) << 8)
                    print("[802.11-\(tag)] Received DEAUTH from GO while authing (reason=\(reason))")
                } else {
                    rxOther += 1
                }
            }
            usleep(5_000)
        }
        guard authed else {
            if let st = client.getStatus() {
                let dTx = st.tx_mgmt_count &- txStart
                let dRx = st.rx_mgmt_count &- rxStart
                print("[802.11-\(tag)] Authentication timed out! delta_tx=\(dTx) delta_rx=\(dRx) beacons=\(rxBeacons) probes=\(rxProbeResps) other=\(rxOther) rebinds=\(rebindsDone) fw_err=0x\(String(st.fw_last_error, radix: 16))")
            } else {
                print("[802.11-\(tag)] Authentication timed out!")
            }
            return false
        }

        // Send Association Request (with self-healing PHY 0 rebind if AWDL toggled right between Auth & Assoc!)
        let assocStart = Date()
        let assocDeadline = assocStart.addingTimeInterval(6.0)
        lastTx = Date.distantPast
        var assocRebinds = 0
        while Date() < assocDeadline {
            if shouldCancel() {
                print("[802.11-\(tag)] Cancelled during Association.")
                return false
            }
            let now = Date()
            let assocElapsed = now.timeIntervalSince(assocStart)
            if (assocRebinds == 0 && assocElapsed >= 1.8) || (assocRebinds == 1 && assocElapsed >= 3.8) {
                assocRebinds += 1
                print("[802.11-\(tag)] No AssocResp after \(String(format: "%.1f", assocElapsed))s -> refreshing kernel connectGO binding (rebind #\(assocRebinds))...")
                _ = client.connectGO(bssid: group.goBSSID, channel: group.operChannel, bandwidthMHz: 20, ssid: group.ssid)
                while client.rxMgmt() != nil {}
                _ = client.txMgmt(buildOpenAuthReq(bssid: group.goBSSID), channel: group.operChannel)
                usleep(40_000)
                lastTx = Date.distantPast
            }
            if now.timeIntervalSince(lastTx) >= 0.35 {
                _ = client.txMgmt(buildAssocReq(bssid: group.goBSSID, ssid: group.ssid, wpa2: wpa2), channel: group.operChannel)
                lastTx = now
            }
            while let rx = client.rxMgmt() {
                let b = rx.bytes
                guard b.count >= 26 else { continue }
                let sub = b[0] & 0xFC
                let sa = Array(b[10..<16])
                if sub == 0x10, b.count >= 30, sa == group.goBSSID {
                    let status = UInt16(b[26]) | (UInt16(b[27]) << 8)
                    let aid = (UInt16(b[28]) | (UInt16(b[29]) << 8)) & 0x3FFF
                    if status == 0 {
                        print("[802.11-\(tag)] Association SUCCESS (AID=\(aid) rebinds=\(assocRebinds))!")
                        return true
                    } else {
                        print("[802.11-\(tag)] Assoc rejected status=\(status)")
                        return false
                    }
                } else if sub == 0xC0, sa == group.goBSSID {
                    // GO lost our Auth state -> immediately re-send OpenAuth + retry Assoc!
                    _ = client.txMgmt(buildOpenAuthReq(bssid: group.goBSSID), channel: group.operChannel)
                }
            }
            usleep(5_000)
        }
        print("[802.11-\(tag)] Association timed out (rebinds=\(assocRebinds))!")
        return false
    }

    // MARK: - Step 3.3: WSC 2.0 (WPS-PBC) Enrollee Protocol M1..M8

    func sendDeauth(bssid: [UInt8], channel: UInt32) {
        var f: [UInt8] = [0xC0, 0x00, 0x00, 0x00] // Deauthentication
        f.append(contentsOf: bssid)
        f.append(contentsOf: p2pMAC)
        f.append(contentsOf: bssid)
        f.append(contentsOf: nextSeqBytes())
        f.append(contentsOf: [0x03, 0x00]) // Reason: Leaving BSS
        _ = client.txMgmt(f, channel: channel)
    }

    private func sendEAPOL(goBSSID: [UInt8], type: UInt8, body: [UInt8]) {
        var eth: [UInt8] = []
        eth.append(contentsOf: goBSSID)
        eth.append(contentsOf: p2pMAC)
        eth.append(contentsOf: [0x88, 0x8E])
        eth.append(contentsOf: [0x01, type, UInt8((body.count >> 8) & 0xFF), UInt8(body.count & 0xFF)])
        eth.append(contentsOf: body)
        if !client.txData(eth) {
            let err = client.getStatus()?.fw_last_error ?? 0
            print("[EAPOL] WARNING: txData failed (len=\(eth.count) fw_err=0x\(String(err, radix: 16)))")
        }
    }

    private func sendEAPWSC(goBSSID: [UInt8], eapId: UInt8, opCode: UInt8, wscPayload: [UInt8]) {
        let eapLen = 14 + wscPayload.count
        var eap: [UInt8] = [
            0x02, eapId, UInt8((eapLen >> 8) & 0xFF), UInt8(eapLen & 0xFF), // EAP-Response
            0xFE,                   // Expanded Type
            0x00, 0x37, 0x2A,       // WFA Vendor ID
            0x00, 0x00, 0x00, 0x01, // WSC Vendor Type
            opCode, 0x00            // OpCode, Flags=0
        ]
        eap.append(contentsOf: wscPayload)
        sendEAPOL(goBSSID: goBSSID, type: 0x00, body: eap)
    }

    private static func parseWPSTLVs(_ data: [UInt8]) -> [(UInt16, [UInt8])] {
        var out: [(UInt16, [UInt8])] = []
        var off = 0
        while off + 4 <= data.count {
            let t = (UInt16(data[off]) << 8) | UInt16(data[off + 1])
            let l = Int((UInt16(data[off + 2]) << 8) | UInt16(data[off + 3]))
            if off + 4 + l > data.count { break }
            out.append((t, Array(data[(off + 4)..<(off + 4 + l)])))
            off += 4 + l
        }
        return out
    }

    private static func wpsAttr(_ tlvs: [(UInt16, [UInt8])], _ type: UInt16) -> [UInt8]? {
        return tlvs.first(where: { $0.0 == type })?.1
    }

    private static func stripAuthenticator(_ msg: [UInt8]) -> [UInt8] {
        // Authenticator (0x1005, len 8) is always the final 12 bytes
        if msg.count >= 12 && msg[msg.count - 12] == 0x10 && msg[msg.count - 11] == 0x05 &&
           msg[msg.count - 10] == 0x00 && msg[msg.count - 9] == 0x08 {
            return Array(msg.prefix(msg.count - 12))
        }
        return msg
    }

    func performWPSPBC(group: P2PGroupInfo, timeoutSec: Double = 20.0, shouldCancel: () -> Bool = { false }) -> (ssid: String, pmk: [UInt8])? {
        if shouldCancel() { return nil }
        while client.rxData() != nil {}

        let (dhPriv, dhPub) = P2PCrypto.dhGenerateKeyPair()
        let enrolleeNonce = P2PCrypto.randomBytes(16)
        let uuidE = P2PCrypto.randomBytes(16)
        let es1 = P2PCrypto.randomBytes(16)
        let es2 = P2PCrypto.randomBytes(16)

        var registrarNonce: [UInt8] = []
        var authKey: [UInt8] = []
        var keyWrapKey: [UInt8] = []
        var lastSentMsg: [UInt8] = []
        var m1Bytes: [UInt8] = []
        var fragAccum: [UInt8] = []

        func buildM1() -> [UInt8] {
            var m: [UInt8] = []
            m.append(contentsOf: Self.wpsTLV(0x104A, [0x10]))       // Version 1.0
            m.append(contentsOf: Self.wpsTLV(0x1022, [0x04]))       // Message Type: M1
            m.append(contentsOf: Self.wpsTLV(0x1047, uuidE))        // UUID-E
            m.append(contentsOf: Self.wpsTLV(0x1020, p2pMAC))       // MAC Address
            m.append(contentsOf: Self.wpsTLV(0x101A, enrolleeNonce))// Enrollee Nonce
            m.append(contentsOf: Self.wpsTLV(0x1032, dhPub))        // Public Key (192B)
            m.append(contentsOf: Self.wpsTLV(0x1004, [0x00, 0x22])) // Auth Type Flags: Open + WPA2PSK
            m.append(contentsOf: Self.wpsTLV(0x1010, [0x00, 0x09])) // Encr Type Flags: None + AES
            m.append(contentsOf: Self.wpsTLV(0x100D, [0x01]))       // Conn Type Flags: ESS
            m.append(contentsOf: Self.wpsTLV(0x1008, [0x00, 0x80])) // Config Methods: PushButton
            m.append(contentsOf: Self.wpsTLV(0x1044, [0x01]))       // WPS State: Unconfigured
            m.append(contentsOf: Self.wpsTLV(0x1021, Array("Apple".utf8)))       // Manufacturer
            m.append(contentsOf: Self.wpsTLV(0x1023, Array("MacBookPro".utf8)))  // Model Name
            m.append(contentsOf: Self.wpsTLV(0x1024, Array("16,2".utf8)))        // Model Number
            m.append(contentsOf: Self.wpsTLV(0x1042, Array("0001".utf8)))        // Serial Number
            m.append(contentsOf: Self.wpsTLV(0x1054, [0x00, 0x01, 0x00, 0x50, 0xF2, 0x04, 0x00, 0x01])) // Pri Dev Type
            m.append(contentsOf: Self.wpsTLV(0x1011, Array("MacBook Pro".utf8))) // Device Name
            m.append(contentsOf: Self.wpsTLV(0x103C, [0x03]))       // RF Bands: 2.4 + 5 GHz
            m.append(contentsOf: Self.wpsTLV(0x1002, [0x00, 0x00])) // Assoc State: Not Assoc
            m.append(contentsOf: Self.wpsTLV(0x1012, [0x00, 0x04])) // Device Password ID: PBC
            m.append(contentsOf: Self.wpsTLV(0x1009, [0x00, 0x00])) // Config Error: No Error
            m.append(contentsOf: Self.wpsTLV(0x102D, [0x80, 0x00, 0x00, 0x00])) // OS Version
            m.append(contentsOf: Self.wpsTLV(0x1049, [0x00, 0x37, 0x2A, 0x00, 0x01, 0x20])) // WFA Version2
            return m
        }

        func appendAuth(prevMsg: [UInt8], currMsg: [UInt8]) -> [UInt8] {
            var buf = prevMsg
            buf.append(contentsOf: currMsg)
            let auth = Array(P2PCrypto.hmacSHA256(key: authKey, data: buf).prefix(8))
            var out = currMsg
            out.append(contentsOf: Self.wpsTLV(0x1005, auth))
            return out
        }

        func encryptSettings(_ innerTLVs: [UInt8]) -> [UInt8]? {
            let kwAuth = Array(P2PCrypto.hmacSHA256(key: authKey, data: innerTLVs).prefix(8))
            var plain = innerTLVs
            plain.append(contentsOf: Self.wpsTLV(0x101E, kwAuth))
            let iv = P2PCrypto.randomBytes(16)
            guard let ct = P2PCrypto.aes128CBCEncrypt(key: keyWrapKey, iv: iv, plaintext: plain) else { return nil }
            return iv + ct
        }

        print("[WPS-PBC] Sending EAPOL-Start to LG TV GO...")
        sendEAPOL(goBSSID: group.goBSSID, type: 0x01, body: [])

        let deadline = Date().addingTimeInterval(timeoutSec)
        var lastStart = Date()
        var sawIdentity = false
        var sawWscStart = false
        var lastEapId: UInt8 = 0xFF
        var lastIdentityResp: [UInt8] = []
        var lastIdentitySent = Date.distantPast

        while Date() < deadline {
            if shouldCancel() {
                print("[WPS-PBC] Cancelled.")
                return nil
            }
            // Check for unexpected Deauth/Disassoc mgmt frames from TV!
            while let mrx = client.rxMgmt() {
                let mb = mrx.bytes
                if mb.count >= 26, Array(mb[10..<16]) == group.goBSSID {
                    let sub = mb[0] & 0xFC
                    if sub == 0xC0 || sub == 0xA0 {
                        let reason = UInt16(mb[24]) | (UInt16(mb[25]) << 8)
                        print("[WPS-PBC] RECEIVED \(sub == 0xC0 ? "DEAUTH" : "DISASSOC") from TV GO! reason=\(reason)")
                    }
                }
            }
            if !sawIdentity && Date().timeIntervalSince(lastStart) >= 1.5 {
                sendEAPOL(goBSSID: group.goBSSID, type: 0x01, body: [])
                lastStart = Date()
            } else if sawIdentity && !sawWscStart && !lastIdentityResp.isEmpty && Date().timeIntervalSince(lastIdentitySent) >= 2.0 {
                sendEAPOL(goBSSID: group.goBSSID, type: 0x00, body: lastIdentityResp)
                lastIdentitySent = Date()
                print("[WPS-PBC] Retried EAP-Response/Identity (id=\(lastEapId))")
            }
            guard let eth = client.rxData() else {
                usleep(5_000)
                continue
            }
            let ethType = eth.count >= 14 ? ((UInt16(eth[12]) << 8) | UInt16(eth[13])) : 0
            print("[WPS-PBC-RX] len=\(eth.count) type=0x\(String(ethType, radix: 16)) head=\(P2PCrypto.bytesToHex(Array(eth.prefix(min(36, eth.count)))))")
            guard eth.count >= 22, eth[12] == 0x88, eth[13] == 0x8E else { continue }
            let eapolType = eth[15]
            guard eapolType == 0x00 else { continue } // EAP-Packet
            let eapBodyLen = Int((UInt16(eth[16]) << 8) | UInt16(eth[17]))
            guard eth.count >= 18 + eapBodyLen, eapBodyLen >= 4 else { continue }
            let eap = Array(eth[18..<(18 + eapBodyLen)])
            let eapCode = eap[0]
            let eapId = eap[1]
            if eapCode == 4 { // EAP-Failure
                print("[WPS-PBC] Received EAP-Failure (id=\(eapId))")
                continue
            }
            guard eapCode == 1, eap.count >= 5 else { continue } // EAP-Request
            let eapType = eap[4]

            if eapType == 1 {
                // EAP-Request/Identity
                sawIdentity = true
                lastEapId = eapId
                let ident = Array("WFA-SimpleConfig-Enrollee-1-0".utf8)
                let len = 5 + ident.count
                var resp: [UInt8] = [0x02, eapId, UInt8((len >> 8) & 0xFF), UInt8(len & 0xFF), 0x01]
                resp.append(contentsOf: ident)
                lastIdentityResp = resp
                lastIdentitySent = Date()
                sendEAPOL(goBSSID: group.goBSSID, type: 0x00, body: resp)
                print("[WPS-PBC] Replied EAP-Response/Identity (id=\(eapId), WFA-SimpleConfig-Enrollee-1-0)")
                continue
            }

            guard eapType == 0xFE, eap.count >= 14,
                  eap[5] == 0x00, eap[6] == 0x37, eap[7] == 0x2A,
                  eap[11] == 0x01 else { continue }
            let opCode = eap[12]
            let flags = eap[13]
            _ = lastEapId

            if opCode == 0x01 {
                // WSC_Start -> send M1
                sawWscStart = true
                m1Bytes = buildM1()
                lastSentMsg = m1Bytes
                sendEAPWSC(goBSSID: group.goBSSID, eapId: eapId, opCode: 0x04, wscPayload: m1Bytes)
                print("[WPS-PBC] Received WSC_Start -> Sent M1 (\(m1Bytes.count) bytes)")
                continue
            }

            if opCode == 0x04 {
                // WSC_MSG (handle optional fragmentation)
                var payOff = 14
                if (flags & 0x02) != 0 { payOff += 2 } // LF: 2-byte total length field present
                if payOff <= eap.count {
                    fragAccum.append(contentsOf: eap[payOff...])
                }
                if (flags & 0x01) != 0 {
                    // MF (More Fragments) -> send WSC_FRAG_ACK
                    sendEAPWSC(goBSSID: group.goBSSID, eapId: eapId, opCode: 0x06, wscPayload: [])
                    continue
                }
                let msg = fragAccum
                fragAccum.removeAll()
                let tlvs = Self.parseWPSTLVs(msg)
                let msgType = Self.wpsAttr(tlvs, 0x1022)?.first ?? 0

                switch msgType {
                case 0x05: // M2
                    guard let rNonce = Self.wpsAttr(tlvs, 0x1039),
                          let pkR = Self.wpsAttr(tlvs, 0x1032), pkR.count == 192 else {
                        print("[WPS-PBC] M2 missing Registrar Nonce or PubKey!")
                        return nil
                    }
                    registrarNonce = rNonce
                    let shared = P2PCrypto.dhComputeSharedSecret(priv: dhPriv, peerPub: pkR)
                    let dhKey = P2PCrypto.sha256(shared)
                    var kdkIn = enrolleeNonce
                    kdkIn.append(contentsOf: p2pMAC)
                    kdkIn.append(contentsOf: registrarNonce)
                    let kdk = P2PCrypto.hmacSHA256(key: dhKey, data: kdkIn)
                    let keys = P2PCrypto.wscKDF(key: kdk)
                    authKey = Array(keys[0..<32])
                    keyWrapKey = Array(keys[32..<48])

                    // Verify M2 Authenticator
                    if let rxAuth = Self.wpsAttr(tlvs, 0x1005) {
                        let calc = Array(P2PCrypto.hmacSHA256(key: authKey, data: m1Bytes + Self.stripAuthenticator(msg)).prefix(8))
                        if calc != rxAuth {
                            print("[WPS-PBC] M2 Authenticator mismatch! (check DH)")
                            return nil
                        }
                    }

                    // Compute E-Hash1 & E-Hash2 for PBC PIN "00000000"
                    let pskHalf = Array(P2PCrypto.hmacSHA256(key: authKey, data: Array("0000".utf8)).prefix(16))
                    let eHash1 = P2PCrypto.hmacSHA256(key: authKey, data: es1 + pskHalf + dhPub + pkR)
                    let eHash2 = P2PCrypto.hmacSHA256(key: authKey, data: es2 + pskHalf + dhPub + pkR)

                    var m3: [UInt8] = []
                    m3.append(contentsOf: Self.wpsTLV(0x104A, [0x10]))
                    m3.append(contentsOf: Self.wpsTLV(0x1022, [0x07])) // M3
                    m3.append(contentsOf: Self.wpsTLV(0x1039, registrarNonce))
                    m3.append(contentsOf: Self.wpsTLV(0x1014, eHash1))
                    m3.append(contentsOf: Self.wpsTLV(0x1015, eHash2))
                    m3.append(contentsOf: Self.wpsTLV(0x1049, [0x00, 0x37, 0x2A, 0x00, 0x01, 0x20]))
                    m3 = appendAuth(prevMsg: msg, currMsg: m3)
                    lastSentMsg = m3
                    sendEAPWSC(goBSSID: group.goBSSID, eapId: eapId, opCode: 0x04, wscPayload: m3)
                    print("[WPS-PBC] M2 verified (DH-1536 OK!) -> Sent M3")

                case 0x08: // M4 -> send M5 (encrypted E-SNonce1)
                    guard let enc = encryptSettings(Self.wpsTLV(0x1016, es1)) else { return nil }
                    var m5: [UInt8] = []
                    m5.append(contentsOf: Self.wpsTLV(0x104A, [0x10]))
                    m5.append(contentsOf: Self.wpsTLV(0x1022, [0x09])) // M5
                    m5.append(contentsOf: Self.wpsTLV(0x1039, registrarNonce))
                    m5.append(contentsOf: Self.wpsTLV(0x1018, enc))
                    m5.append(contentsOf: Self.wpsTLV(0x1049, [0x00, 0x37, 0x2A, 0x00, 0x01, 0x20]))
                    m5 = appendAuth(prevMsg: msg, currMsg: m5)
                    lastSentMsg = m5
                    sendEAPWSC(goBSSID: group.goBSSID, eapId: eapId, opCode: 0x04, wscPayload: m5)
                    print("[WPS-PBC] M4 received -> Sent M5")

                case 0x0A: // M6 -> send M7 (encrypted E-SNonce2)
                    guard let enc = encryptSettings(Self.wpsTLV(0x1017, es2)) else { return nil }
                    var m7: [UInt8] = []
                    m7.append(contentsOf: Self.wpsTLV(0x104A, [0x10]))
                    m7.append(contentsOf: Self.wpsTLV(0x1022, [0x0B])) // M7
                    m7.append(contentsOf: Self.wpsTLV(0x1039, registrarNonce))
                    m7.append(contentsOf: Self.wpsTLV(0x1018, enc))
                    m7.append(contentsOf: Self.wpsTLV(0x1049, [0x00, 0x37, 0x2A, 0x00, 0x01, 0x20]))
                    m7 = appendAuth(prevMsg: msg, currMsg: m7)
                    lastSentMsg = m7
                    sendEAPWSC(goBSSID: group.goBSSID, eapId: eapId, opCode: 0x04, wscPayload: m7)
                    print("[WPS-PBC] M6 received -> Sent M7")

                case 0x0C: // M8 -> decrypt Encrypted Settings & extract WPA2-PSK Credential!
                    guard let encAttr = Self.wpsAttr(tlvs, 0x1018), encAttr.count >= 32 else {
                        print("[WPS-PBC] M8 missing Encrypted Settings!")
                        return nil
                    }
                    let iv = Array(encAttr[0..<16])
                    let ct = Array(encAttr[16...])
                    guard let plain = P2PCrypto.aes128CBCDecrypt(key: keyWrapKey, iv: iv, ciphertext: ct) else {
                        print("[WPS-PBC] M8 AES-128-CBC decrypt failed!")
                        return nil
                    }
                    let decTLVs = Self.parseWPSTLVs(plain)
                    // Credential may be nested inside 0x100E or directly present
                    let credTLVs: [(UInt16, [UInt8])]
                    if let cred = Self.wpsAttr(decTLVs, 0x100E) {
                        credTLVs = Self.parseWPSTLVs(cred)
                    } else {
                        credTLVs = decTLVs
                    }

                    let credSSIDBytes = Self.wpsAttr(credTLVs, 0x1045) ?? Array(group.ssid.utf8)
                    let credSSID = String(bytes: credSSIDBytes, encoding: .utf8) ?? group.ssid
                    guard let netKeyBytes = Self.wpsAttr(credTLVs, 0x1027) else {
                        print("[WPS-PBC] M8 missing Network Key (0x1027)!")
                        return nil
                    }
                    let netKeyStr = String(bytes: netKeyBytes, encoding: .utf8) ?? ""
                    let pmk: [UInt8]
                    if netKeyBytes.count == 64 && netKeyStr.allSatisfy({ $0.isHexDigit }) {
                        pmk = P2PCrypto.hexToBytes(netKeyStr)
                    } else {
                        pmk = P2PCrypto.pbkdf2SHA1(passphrase: netKeyStr, ssid: credSSIDBytes)
                    }

                    // Send WSC_Done!
                    var done: [UInt8] = []
                    done.append(contentsOf: Self.wpsTLV(0x104A, [0x10]))
                    done.append(contentsOf: Self.wpsTLV(0x1022, [0x0F])) // WSC_Done
                    done.append(contentsOf: Self.wpsTLV(0x101A, enrolleeNonce))
                    done.append(contentsOf: Self.wpsTLV(0x1039, registrarNonce))
                    done.append(contentsOf: Self.wpsTLV(0x1049, [0x00, 0x37, 0x2A, 0x00, 0x01, 0x20]))
                    sendEAPWSC(goBSSID: group.goBSSID, eapId: eapId, opCode: 0x05, wscPayload: done)
                    print("[WPS-PBC] M8 DECRYPTED SUCCESS! SSID=\"\(credSSID)\" keyLen=\(netKeyBytes.count) -> Sent WSC_Done!")
                    _ = lastSentMsg
                    return (credSSID, pmk)

                default:
                    print("[WPS-PBC] Unexpected WSC msgType=0x\(String(msgType, radix: 16))")
                }
            } else if opCode == 0x03 {
                print("[WPS-PBC] Received WSC_NACK from TV!")
                return nil
            }
        }
        if let st = client.getStatus() {
            print("[WPS-PBC] Timed out! kernel status: mode=\(st.mode) ch=\(st.p2p_channel) shared_phy0=\(st.shared_phy0) tx_data=\(st.tx_data_count) rx_data=\(st.rx_data_count) fw_err=0x\(String(st.fw_last_error, radix: 16))")
        } else {
            print("[WPS-PBC] Timed out waiting for WPS M1..M8!")
        }
        return nil
    }

    // MARK: - Step 3.4: IEEE 802.11i WPA2-PSK 4-Way Handshake (M1..M4)

    func performWPA2Handshake(group: P2PGroupInfo, pmk: [UInt8], timeoutSec: Double = 10.0, shouldCancel: () -> Bool = { false }) -> P2PConnectionResult? {
        if shouldCancel() { return nil }
        while client.rxData() != nil {}
        let sNonce = P2PCrypto.randomBytes(32)
        var ptk: (kck: [UInt8], kek: [UInt8], tk: [UInt8])?
        var gotM1 = false

        print("[WPA2-4Way] Waiting for EAPOL-Key M1 from LG TV GO...")
        let deadline = Date().addingTimeInterval(timeoutSec)

        while Date() < deadline {
            if shouldCancel() {
                print("[WPA2-4Way] Cancelled.")
                return nil
            }
            guard let eth = client.rxData() else {
                usleep(5_000)
                continue
            }
            guard eth.count >= 18 + 95, eth[12] == 0x88, eth[13] == 0x8E, eth[15] == 0x03 else { continue }
            let eapolBodyLen = Int((UInt16(eth[16]) << 8) | UInt16(eth[17]))
            guard eth.count >= 18 + eapolBodyLen, eapolBodyLen >= 95 else { continue }

            let eapolFrame = Array(eth[14..<(18 + eapolBodyLen)])
            let kd = Array(eth[18..<(18 + eapolBodyLen)]) // EAPOL-Key descriptor
            let descType = kd[0]
            guard descType == 0x02 else { continue } // RSN
            let keyInfo = (UInt16(kd[1]) << 8) | UInt16(kd[2])
            let replay = Array(kd[5..<13])
            let aNonce = Array(kd[13..<45])
            let keyDataLen = Int((UInt16(kd[93]) << 8) | UInt16(kd[94]))

            let isPairwise = (keyInfo & 0x0008) != 0
            let isInstall  = (keyInfo & 0x0040) != 0
            let isAck      = (keyInfo & 0x0080) != 0
            let isMIC      = (keyInfo & 0x0100) != 0
            let isSecure   = (keyInfo & 0x0200) != 0
            let isEncData  = (keyInfo & 0x1000) != 0

            if isPairwise && isAck && !isMIC {
                // M1! Derive PTK and send M2
                let derived = P2PCrypto.wpa2DerivePTK(pmk: pmk, aa: group.goBSSID, spa: p2pMAC, aNonce: aNonce, sNonce: sNonce)
                ptk = derived
                gotM1 = true

                var m2Body = [UInt8](repeating: 0, count: 95 + Self.rsnIE.count)
                m2Body[0] = 0x02                   // RSN
                m2Body[1] = 0x01; m2Body[2] = 0x0A // Key Info: Version 2 | Pairwise | MIC
                m2Body[3] = 0x00; m2Body[4] = 0x10 // Key Len = 16
                m2Body.replaceSubrange(5..<13, with: replay)
                m2Body.replaceSubrange(13..<45, with: sNonce)
                m2Body[93] = UInt8((Self.rsnIE.count >> 8) & 0xFF)
                m2Body[94] = UInt8(Self.rsnIE.count & 0xFF)
                m2Body.replaceSubrange(95..<(95 + Self.rsnIE.count), with: Self.rsnIE)

                // Compute MIC over EAPOL header + body with MIC field zeroed
                var micInput: [UInt8] = [0x01, 0x03, UInt8((m2Body.count >> 8) & 0xFF), UInt8(m2Body.count & 0xFF)]
                micInput.append(contentsOf: m2Body)
                let mic = Array(P2PCrypto.hmacSHA1(key: derived.kck, data: micInput).prefix(16))
                m2Body.replaceSubrange(77..<93, with: mic)

                sendEAPOL(goBSSID: group.goBSSID, type: 0x03, body: m2Body)
                print("[WPA2-4Way] Received M1 -> Derived PTK -> Sent M2")

            } else if gotM1 && isPairwise && isAck && isMIC && isSecure && isInstall, let derived = ptk {
                // M3! Verify MIC, unwrap Key Data for GTK (+ optional WFA P2P IP KDE), send M4!
                var rxForMic = eapolFrame
                for i in (4 + 77)..<(4 + 93) { rxForMic[i] = 0 }
                let expectedMic = Array(P2PCrypto.hmacSHA1(key: derived.kck, data: rxForMic).prefix(16))
                let rxMic = Array(kd[77..<93])
                guard expectedMic == rxMic else {
                    print("[WPA2-4Way] M3 MIC mismatch!")
                    continue
                }

                var gtk: [UInt8] = [UInt8](repeating: 0, count: 16)
                var gtkIdx: UInt8 = 1
                var clientIP: [UInt8]? = nil
                var maskIP: [UInt8]? = nil
                var goIP: [UInt8]? = nil

                if isEncData && keyDataLen >= 24 && kd.count >= 95 + keyDataLen {
                    let wrapped = Array(kd[95..<(95 + keyDataLen)])
                    if let unwrapped = P2PCrypto.aesKeyUnwrap(kek: derived.kek, wrapped: wrapped) {
                        var off = 0
                        while off + 2 <= unwrapped.count {
                            let tag = unwrapped[off]
                            if tag == 0xDD {
                                let len = Int(unwrapped[off + 1])
                                if off + 2 + len > unwrapped.count { break }
                                if len >= 6 && unwrapped[off + 2] == 0x00 && unwrapped[off + 3] == 0x0F &&
                                   unwrapped[off + 4] == 0xAC && unwrapped[off + 5] == 0x01 {
                                    // GTK KDE: [flags][rsv][GTK 16B]
                                    gtkIdx = unwrapped[off + 6] & 0x03
                                    if len >= 22 {
                                        gtk = Array(unwrapped[(off + 8)..<(off + 24)])
                                    }
                                } else if len >= 16 && unwrapped[off + 2] == 0x50 && unwrapped[off + 3] == 0x6F &&
                                          unwrapped[off + 4] == 0x9A && unwrapped[off + 5] == 0x03 {
                                    // WFA P2P IP Address Allocation KDE!
                                    clientIP = Array(unwrapped[(off + 6)..<(off + 10)])
                                    maskIP   = Array(unwrapped[(off + 10)..<(off + 14)])
                                    goIP     = Array(unwrapped[(off + 14)..<(off + 18)])
                                    print("[WPA2-4Way] WFA P2P IP KDE found! client=\(clientIP!.map(String.init).joined(separator: ".")) go=\(goIP!.map(String.init).joined(separator: "."))")
                                }
                                off += 2 + len
                            } else if tag == 0x00 {
                                break // padding
                            } else {
                                let len = Int(unwrapped[off + 1])
                                off += 2 + len
                            }
                        }
                    } else {
                        print("[WPA2-4Way] M3 AES Key Unwrap failed!")
                        return nil
                    }
                }

                // Send M4 (before installing PTK so M4 goes unencrypted per IEEE 802.11i!)
                var m4Body = [UInt8](repeating: 0, count: 95)
                m4Body[0] = 0x02
                m4Body[1] = 0x03; m4Body[2] = 0x0A // Key Info: Version 2 | Pairwise | MIC | Secure
                m4Body[3] = 0x00; m4Body[4] = 0x00 // Key Len = 0
                m4Body.replaceSubrange(5..<13, with: replay)
                var m4Input: [UInt8] = [0x01, 0x03, 0x00, 95]
                m4Input.append(contentsOf: m4Body)
                let m4Mic = Array(P2PCrypto.hmacSHA1(key: derived.kck, data: m4Input).prefix(16))
                m4Body.replaceSubrange(77..<93, with: m4Mic)

                sendEAPOL(goBSSID: group.goBSSID, type: 0x03, body: m4Body)
                usleep(30_000) // allow M4 TX to complete before installing hardware PTK!

                // Install CCMP-128 PTK and GTK into Intel AX201 firmware STA 4!
                guard client.installKey(type: kItlP2PKeyTypePairwiseCCMP, index: 0, key: derived.tk) else {
                    print("[WPA2-4Way] Kernel installKey(PTK) failed!")
                    return nil
                }
                if gtk.contains(where: { $0 != 0 }) {
                    _ = client.installKey(type: kItlP2PKeyTypeGroupCCMP, index: gtkIdx, key: gtk)
                }
                print("[WPA2-4Way] M3 verified -> Sent M4 -> Installed hardware CCMP PTK + GTK(idx=\(gtkIdx)) on AX201 STA 4!")
                return P2PConnectionResult(
                    group: group,
                    pmk: pmk,
                    ptkTK: derived.tk,
                    gtk: gtk,
                    gtkIndex: gtkIdx,
                    assignedClientIP: clientIP,
                    assignedMask: maskIP,
                    assignedGOIP: goIP
                )
            }
        }
        print("[WPA2-4Way] Timed out waiting for 4-Way Handshake!")
        return nil
    }
}
