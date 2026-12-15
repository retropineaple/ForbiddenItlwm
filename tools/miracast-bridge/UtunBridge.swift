import Foundation
import Darwin

// Userspace DHCP client + ARP responder + macOS utun IPv4 <-> ItlP2PService (802.3) bridge.
// Allows macOS standard BSD TCP/UDP sockets (WFDRTSPServer :7236 + QuickSync RTP UDP)
// to communicate seamlessly with LG TV GO (192.168.49.1) over encrypted AX201 P2P STA 4.

final class P2PUtunBridge {
    private let client: KernelP2PClient
    private let p2pMAC: [UInt8]
    private let goBSSID: [UInt8]
    private var myIP: [UInt8]
    private var goIP: [UInt8]
    private var utunFD: Int32 = -1
    private(set) var ifName: String = ""
    private var running = false
    private let txLock = NSLock()

    var txPackets: UInt64 = 0
    var rxPackets: UInt64 = 0

    init(client: KernelP2PClient, p2pMAC: [UInt8], goBSSID: [UInt8], myIP: [UInt8], goIP: [UInt8]) {
        self.client = client
        self.p2pMAC = p2pMAC
        self.goBSSID = goBSSID
        self.myIP = myIP
        self.goIP = goIP
    }

    var myIPString: String { myIP.map(String.init).joined(separator: ".") }
    var goIPString: String { goIP.map(String.init).joined(separator: ".") }

    // MARK: - Userspace DHCPv4 Client over ItlP2PService txData / rxData

    private static func ipv4Checksum(_ hdr: [UInt8]) -> UInt16 {
        var sum: UInt32 = 0
        var i = 0
        while i + 1 < hdr.count {
            sum += (UInt32(hdr[i]) << 8) | UInt32(hdr[i + 1])
            i += 2
        }
        if i < hdr.count { sum += UInt32(hdr[i]) << 8 }
        while (sum >> 16) != 0 { sum = (sum & 0xFFFF) + (sum >> 16) }
        return ~UInt16(sum & 0xFFFF)
    }

    private static func buildDHCPFrame(srcMAC: [UInt8], xid: UInt32, msgType: UInt8, reqIP: [UInt8]?, serverIP: [UInt8]?) -> [UInt8] {
        var bootp = [UInt8](repeating: 0, count: 240)
        bootp[0] = 0x01 // BOOTREQUEST
        bootp[1] = 0x01 // Ethernet
        bootp[2] = 0x06 // HLEN 6
        bootp[4] = UInt8((xid >> 24) & 0xFF)
        bootp[5] = UInt8((xid >> 16) & 0xFF)
        bootp[6] = UInt8((xid >> 8) & 0xFF)
        bootp[7] = UInt8(xid & 0xFF)
        bootp[10] = 0x00 // Unicast reply (encrypted with PTK, avoids GTK broadcast dependency)
        bootp.replaceSubrange(28..<34, with: srcMAC)
        // Magic cookie: 99.130.83.99
        bootp[236] = 0x63; bootp[237] = 0x82; bootp[238] = 0x53; bootp[239] = 0x63

        // Options
        var opts: [UInt8] = [53, 1, msgType] // DHCP Message Type
        if let r = reqIP, r.count == 4 {
            opts.append(contentsOf: [50, 4] + r)
        }
        if let s = serverIP, s.count == 4 {
            opts.append(contentsOf: [54, 4] + s)
        }
        opts.append(contentsOf: [55, 3, 1, 3, 6]) // Param Request: Subnet, Router, DNS
        opts.append(255) // End
        while (bootp.count + opts.count) < 300 { opts.append(0) }
        let dhcp = bootp + opts

        // UDP header (68 -> 67, checksum 0 optional in IPv4)
        let udpLen = 8 + dhcp.count
        let udp: [UInt8] = [
            0x00, 0x44, 0x00, 0x43,
            UInt8((udpLen >> 8) & 0xFF), UInt8(udpLen & 0xFF),
            0x00, 0x00
        ]

        // IPv4 header (0.0.0.0 -> 255.255.255.255)
        let ipLen = 20 + udpLen
        var ip: [UInt8] = [
            0x45, 0x00, UInt8((ipLen >> 8) & 0xFF), UInt8(ipLen & 0xFF),
            0x12, 0x34, 0x00, 0x00,
            64, 17, 0x00, 0x00,
            0, 0, 0, 0,
            255, 255, 255, 255
        ]
        let csum = ipv4Checksum(ip)
        ip[10] = UInt8((csum >> 8) & 0xFF)
        ip[11] = UInt8(csum & 0xFF)

        var eth: [UInt8] = [0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF]
        eth.append(contentsOf: srcMAC)
        eth.append(contentsOf: [0x08, 0x00])
        eth.append(contentsOf: ip)
        eth.append(contentsOf: udp)
        eth.append(contentsOf: dhcp)
        return eth
    }

    static func acquireIPv4ViaDHCP(client: KernelP2PClient, p2pMAC: [UInt8], fallbackClientIP: [UInt8]?, fallbackGOIP: [UInt8]?, timeoutSec: Double = 4.0, shouldCancel: () -> Bool = { false }) -> (myIP: [UInt8], goIP: [UInt8])? {
        if shouldCancel() { return nil }
        let xid = UInt32.random(in: 0x1000_0000...0xFFFF_FFFE)
        let discover = buildDHCPFrame(srcMAC: p2pMAC, xid: xid, msgType: 1, reqIP: nil, serverIP: nil)
        print("[DHCP] Sending DHCPDISCOVER over encrypted P2P link...")
        _ = client.txData(discover)

        let deadline = Date().addingTimeInterval(timeoutSec)
        var offeredIP: [UInt8]?
        var serverIP: [UInt8]?
        var sentReq = false
        var lastTx = Date()

        while Date() < deadline {
            if shouldCancel() {
                print("[DHCP] Cancelled.")
                return nil
            }
            if Date().timeIntervalSince(lastTx) >= 1.0 {
                if let off = offeredIP {
                    _ = client.txData(buildDHCPFrame(srcMAC: p2pMAC, xid: xid, msgType: 3, reqIP: off, serverIP: serverIP))
                } else {
                    _ = client.txData(discover)
                }
                lastTx = Date()
            }
            guard let eth = client.rxData() else {
                usleep(5_000)
                continue
            }
            // Check IPv4 UDP 67 -> 68
            guard eth.count >= 14 + 20 + 8 + 240, eth[12] == 0x08, eth[13] == 0x00 else { continue }
            let ihl = Int(eth[14] & 0x0F) * 4
            guard eth[14 + 9] == 17, eth.count >= 14 + ihl + 8 + 240 else { continue }
            let udpOff = 14 + ihl
            let dstPort = (UInt16(eth[udpOff + 2]) << 8) | UInt16(eth[udpOff + 3])
            guard dstPort == 68 else { continue }
            let dhcpOff = udpOff + 8
            let rxXid = (UInt32(eth[dhcpOff + 4]) << 24) | (UInt32(eth[dhcpOff + 5]) << 16) |
                        (UInt32(eth[dhcpOff + 6]) << 8) | UInt32(eth[dhcpOff + 7])
            guard eth[dhcpOff] == 0x02, rxXid == xid else { continue }

            let yiaddr = Array(eth[(dhcpOff + 16)..<(dhcpOff + 20)])
            var msgType: UInt8 = 0
            var srvId: [UInt8]?
            var router: [UInt8]?
            var optOff = dhcpOff + 240
            while optOff < eth.count {
                let code = eth[optOff]
                if code == 255 { break }
                if code == 0 { optOff += 1; continue }
                guard optOff + 1 < eth.count else { break }
                let len = Int(eth[optOff + 1])
                guard optOff + 2 + len <= eth.count else { break }
                if code == 53 && len >= 1 { msgType = eth[optOff + 2] }
                if code == 54 && len == 4 { srvId = Array(eth[(optOff + 2)..<(optOff + 6)]) }
                if code == 3 && len >= 4 { router = Array(eth[(optOff + 2)..<(optOff + 6)]) }
                optOff += 2 + len
            }

            if msgType == 2 && !sentReq {
                // DHCPOFFER
                offeredIP = yiaddr
                serverIP = srvId ?? router ?? [192, 168, 49, 1]
                sentReq = true
                print("[DHCP] Received DHCPOFFER \(yiaddr.map(String.init).joined(separator: ".")) from \(serverIP!.map(String.init).joined(separator: ".")) -> sending DHCPREQUEST")
                _ = client.txData(buildDHCPFrame(srcMAC: p2pMAC, xid: xid, msgType: 3, reqIP: offeredIP, serverIP: serverIP))
                lastTx = Date()
            } else if msgType == 5 {
                // DHCPACK!
                let go = router ?? srvId ?? serverIP ?? [192, 168, 49, 1]
                print("[DHCP] Received DHCPACK! Assigned IP=\(yiaddr.map(String.init).joined(separator: ".")) GO=\(go.map(String.init).joined(separator: "."))")
                return (yiaddr, go)
            }
        }

        if let fbClient = fallbackClientIP {
            let fbGO = fallbackGOIP ?? [192, 168, 49, 1]
            print("[DHCP] No DHCP reply; using WFA P2P KDE IP=\(fbClient.map(String.init).joined(separator: ".")) GO=\(fbGO.map(String.init).joined(separator: "."))")
            return (fbClient, fbGO)
        }
        print("[DHCP] Timed out; falling back to default P2P subnet 192.168.49.10 -> 192.168.49.1")
        return ([192, 168, 49, 10], [192, 168, 49, 1])
    }

    // MARK: - ARP Helper

    private func sendARP(opcode: UInt16, dstMAC: [UInt8], dstIP: [UInt8]) {
        var eth: [UInt8] = []
        eth.append(contentsOf: dstMAC)
        eth.append(contentsOf: p2pMAC)
        eth.append(contentsOf: [0x08, 0x06]) // ARP
        eth.append(contentsOf: [
            0x00, 0x01, // Ethernet
            0x08, 0x00, // IPv4
            0x06, 0x04, // HLEN=6, PLEN=4
            UInt8((opcode >> 8) & 0xFF), UInt8(opcode & 0xFF)
        ])
        eth.append(contentsOf: p2pMAC)
        eth.append(contentsOf: myIP)
        eth.append(contentsOf: opcode == 1 ? [0,0,0,0,0,0] : dstMAC)
        eth.append(contentsOf: dstIP)
        txLock.lock()
        _ = client.txData(eth)
        txLock.unlock()
    }

    // MARK: - Open & Configure macOS utun Interface

    private static let CTLIOCGINFO: UInt = 0xC0644E03
    private static let UTUN_OPT_IFNAME: Int32 = 2
    private static let SYSPROTO_CONTROL: Int32 = 2
    private static let AF_SYS_CONTROL: UInt16 = 2

    private struct CtlInfo {
        var ctl_id: UInt32 = 0
        var ctl_name: (
            CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar,
            CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar,
            CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar,
            CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar,
            CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar,
            CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar,
            CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar,
            CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar,
            CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar, CChar,
            CChar, CChar, CChar, CChar, CChar, CChar
        ) = (
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        )
    }

    private struct SockaddrCtl {
        var sc_len: UInt8 = 32
        var sc_family: UInt8 = UInt8(AF_SYSTEM)
        var ss_sysaddr: UInt16 = AF_SYS_CONTROL
        var sc_id: UInt32 = 0
        var sc_unit: UInt32 = 0
        var sc_reserved: (UInt32, UInt32, UInt32, UInt32, UInt32) = (0, 0, 0, 0, 0)
    }

    private func runShell(_ path: String, _ args: [String]) {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: path)
        p.arguments = args
        p.standardOutput = FileHandle.nullDevice
        p.standardError = FileHandle.nullDevice
        try? p.run()
        p.waitUntilExit()
    }

    func start() -> Bool {
        let fd = socket(PF_SYSTEM, SOCK_DGRAM, Self.SYSPROTO_CONTROL)
        guard fd >= 0 else {
            print("[utun] socket(PF_SYSTEM) failed: errno=\(errno)")
            return false
        }

        var info = CtlInfo()
        let ctlName = "com.apple.net.utun_control"
        _ = withUnsafeMutableBytes(of: &info.ctl_name) { dst in
            ctlName.withCString { src in
                strncpy(dst.baseAddress!.assumingMemoryBound(to: CChar.self), src, dst.count - 1)
            }
        }
        guard ioctl(fd, Self.CTLIOCGINFO, &info) == 0 else {
            print("[utun] ioctl(CTLIOCGINFO) failed: errno=\(errno)")
            close(fd)
            return false
        }

        var sc = SockaddrCtl()
        sc.sc_len = UInt8(MemoryLayout<SockaddrCtl>.size)
        sc.sc_id = info.ctl_id
        sc.sc_unit = 0 // auto-assign utunN
        let cRes = withUnsafePointer(to: &sc) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                connect(fd, $0, socklen_t(MemoryLayout<SockaddrCtl>.size))
            }
        }
        guard cRes == 0 else {
            print("[utun] connect(utun) failed: errno=\(errno)")
            close(fd)
            return false
        }

        var nameBuf = [CChar](repeating: 0, count: 32)
        var nameLen = socklen_t(nameBuf.count)
        getsockopt(fd, Self.SYSPROTO_CONTROL, Self.UTUN_OPT_IFNAME, &nameBuf, &nameLen)
        self.ifName = String(cString: nameBuf)
        self.utunFD = fd
        self.running = true

        // Configure utun IPv4 + route for LG P2P subnet
        let subnet = "\(myIP[0]).\(myIP[1]).\(myIP[2]).0/24"
        runShell("/sbin/ifconfig", [ifName, "inet", myIPString, goIPString, "netmask", "255.255.255.0", "mtu", "1460", "up"])
        runShell("/sbin/route", ["-n", "add", "-net", subnet, "-interface", ifName])
        print("[utun] Interface \(ifName) UP: \(myIPString) <-> \(goIPString) (subnet \(subnet), mtu 1460)")

        // Announce ourselves to LG TV ARP table immediately
        sendARP(opcode: 2, dstMAC: goBSSID, dstIP: goIP)
        sendARP(opcode: 1, dstMAC: [0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF], dstIP: goIP)

        // Thread 1: utun TX -> ItlP2PService txData
        DispatchQueue.global(qos: .userInteractive).async { [weak self] in
            self?.txLoop()
        }

        // Thread 2: ItlP2PService rxData -> ARP / utun RX
        DispatchQueue.global(qos: .userInteractive).async { [weak self] in
            self?.rxLoop()
        }
        return true
    }

    func stop() {
        running = false
        if utunFD >= 0 {
            close(utunFD)
            utunFD = -1
        }
    }

    private func txLoop() {
        var buf = [UInt8](repeating: 0, count: 2048)
        while running && utunFD >= 0 {
            let n = read(utunFD, &buf, buf.count)
            if n <= 4 {
                if !running { break }
                usleep(1_000)
                continue
            }
            // Check AF_INET (big-endian 0x00000002)
            if buf[0] == 0 && buf[1] == 0 && buf[2] == 0 && buf[3] == UInt8(AF_INET) {
                let ipLen = n - 4
                var eth = [UInt8](repeating: 0, count: 14 + ipLen)
                eth.replaceSubrange(0..<6, with: goBSSID)
                eth.replaceSubrange(6..<12, with: p2pMAC)
                eth[12] = 0x08; eth[13] = 0x00
                eth.replaceSubrange(14..<(14 + ipLen), with: buf[4..<n])

                txLock.lock()
                let ok = client.txData(eth)
                txLock.unlock()
                if ok { txPackets += 1 }
            }
        }
    }

    private func rxLoop() {
        var emptyCount = 0
        while running && utunFD >= 0 {
            if let eth = client.rxData() {
                emptyCount = 0
                guard eth.count >= 14 else { continue }
                let ethType = (UInt16(eth[12]) << 8) | UInt16(eth[13])
                if ethType == 0x0800 && eth.count >= 34 {
                    // IPv4 -> prepend 4-byte AF_INET and inject into utun!
                    var pkt = [UInt8](repeating: 0, count: 4 + (eth.count - 14))
                    pkt[3] = UInt8(AF_INET)
                    pkt.replaceSubrange(4..<pkt.count, with: eth[14...])
                    _ = pkt.withUnsafeBytes { write(utunFD, $0.baseAddress, pkt.count) }
                    rxPackets += 1
                } else if ethType == 0x0806 && eth.count >= 42 {
                    // ARP: if opcode == 1 (Request) for our IP, reply immediately!
                    let opcode = (UInt16(eth[20]) << 8) | UInt16(eth[21])
                    let senderMAC = Array(eth[22..<28])
                    let senderIP  = Array(eth[28..<32])
                    let targetIP  = Array(eth[38..<42])
                    if opcode == 1 && targetIP == myIP {
                        sendARP(opcode: 2, dstMAC: senderMAC, dstIP: senderIP)
                    }
                }
            } else {
                emptyCount += 1
                usleep(emptyCount < 20 ? 300 : 1_500)
            }
        }
    }
}
