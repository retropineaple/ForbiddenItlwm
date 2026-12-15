import Foundation

// Standards-compliant MPEG-2 Transport Stream (ISO/IEC 13818-1) + Wi-Fi Display R1
// (H.264 PID 0x1011, WFD LPCM 48kHz 16-bit stereo PID 0x1100) + RTP/UDP packetizer.

final class MPEGTSMuxer {
    static let tsPacketSize = 188
    static let tsPacketsPerRTP = 7 // 7 * 188 = 1316 bytes (fits MTU 1500 cleanly)
    static let patPID: UInt16 = 0x0000
    static let pmtPID: UInt16 = 0x0100
    static let videoPID: UInt16 = 0x1011
    static let audioPID: UInt16 = 0x1100

    let useAAC: Bool
    private let lock = NSLock()

    private var ccPAT: UInt8 = 0
    private var ccPMT: UInt8 = 0
    private var ccVideo: UInt8 = 0
    private var ccAudio: UInt8 = 0

    private var rtpSeq: UInt16 = UInt16.random(in: 1...60000)
    private let rtpSSRC: UInt32 = UInt32.random(in: 1...UInt32.max)
    private var tsBuffer: [UInt8] = []
    private var videoFramesSent: UInt64 = 0

    private let onRTPPacket: (Data) -> Void

    private static let crc32Table: [UInt32] = {
        var table = [UInt32](repeating: 0, count: 256)
        for i in 0..<256 {
            var crc = UInt32(i) << 24
            for _ in 0..<8 {
                if (crc & 0x8000_0000) != 0 {
                    crc = (crc << 1) ^ 0x04C1_1DB7
                } else {
                    crc <<= 1
                }
            }
            table[i] = crc
        }
        return table
    }()

    init(useAAC: Bool = false, onRTPPacket: @escaping (Data) -> Void) {
        self.useAAC = useAAC
        self.onRTPPacket = onRTPPacket
        self.tsBuffer.reserveCapacity(Self.tsPacketSize * Self.tsPacketsPerRTP)
    }

    static func crc32MPEG2(_ bytes: ArraySlice<UInt8>) -> UInt32 {
        var crc: UInt32 = 0xFFFF_FFFF
        for b in bytes {
            let idx = Int(((crc >> 24) ^ UInt32(b)) & 0xFF)
            crc = (crc << 8) ^ crc32Table[idx]
        }
        return crc
    }

    private func emitTSPacket(_ pkt: [UInt8], pts90k: UInt64, flush: Bool = false) {
        assert(pkt.count == Self.tsPacketSize)
        tsBuffer.append(contentsOf: pkt)
        if tsBuffer.count >= Self.tsPacketSize * Self.tsPacketsPerRTP || (flush && !tsBuffer.isEmpty) {
            flushRTP(pts90k: pts90k)
        }
    }

    func flushRTP(pts90k: UInt64) {
        guard !tsBuffer.isEmpty else { return }
        var rtp = Data(capacity: 12 + tsBuffer.count)
        let ts32 = UInt32(truncatingIfNeeded: pts90k)
        rtp.append(0x80) // V=2, P=0, X=0, CC=0
        rtp.append(33)   // PT=33 (MP2T per RFC 2250 / WFD R1)
        rtp.append(UInt8((rtpSeq >> 8) & 0xFF))
        rtp.append(UInt8(rtpSeq & 0xFF))
        rtpSeq &+= 1
        rtp.append(UInt8((ts32 >> 24) & 0xFF))
        rtp.append(UInt8((ts32 >> 16) & 0xFF))
        rtp.append(UInt8((ts32 >> 8) & 0xFF))
        rtp.append(UInt8(ts32 & 0xFF))
        rtp.append(UInt8((rtpSSRC >> 24) & 0xFF))
        rtp.append(UInt8((rtpSSRC >> 16) & 0xFF))
        rtp.append(UInt8((rtpSSRC >> 8) & 0xFF))
        rtp.append(UInt8(rtpSSRC & 0xFF))
        rtp.append(contentsOf: tsBuffer)
        tsBuffer.removeAll(keepingCapacity: true)
        onRTPPacket(rtp)
    }

    func writePATAndPMT(pts90k: UInt64) {
        emitTSPacket(buildPAT(), pts90k: pts90k)
        emitTSPacket(buildPMT(), pts90k: pts90k)
    }

    private func buildPAT() -> [UInt8] {
        var section: [UInt8] = [
            0x00,             // table_id = PAT
            0xB0, 0x0D,       // section_syntax_indicator=1, length=13
            0x00, 0x01,       // transport_stream_id = 1
            0xC1,             // version=0, current_next=1
            0x00, 0x00,       // section_number=0, last_section_number=0
            0x00, 0x01,       // program_number = 1
            UInt8(0xE0 | ((Self.pmtPID >> 8) & 0x1F)),
            UInt8(Self.pmtPID & 0xFF)
        ]
        let crc = Self.crc32MPEG2(section[...])
        section.append(UInt8((crc >> 24) & 0xFF))
        section.append(UInt8((crc >> 16) & 0xFF))
        section.append(UInt8((crc >> 8) & 0xFF))
        section.append(UInt8(crc & 0xFF))

        var pkt = [UInt8](repeating: 0xFF, count: Self.tsPacketSize)
        pkt[0] = 0x47
        pkt[1] = 0x40 // PUSI=1, PID=0
        pkt[2] = 0x00
        pkt[3] = 0x10 | (ccPAT & 0x0F)
        ccPAT = (ccPAT + 1) & 0x0F
        pkt[4] = 0x00 // pointer_field = 0
        for (i, b) in section.enumerated() { pkt[5 + i] = b }
        return pkt
    }

    private func buildPMT() -> [UInt8] {
        // WFD R1 Table 4-12 LPCM audio descriptor (tag 0x83, length 2):
        // Byte 0: sampling_frequency=010 (48kHz) << 5 | bits_per_sample=00 (16bit) << 3 | emphasis=0 << 2 | reserved=11 -> 0x43
        // Byte 1: number_of_channels=001 (stereo) << 5 | reserved=11111 -> 0x3F
        let lpcmDesc: [UInt8] = [0x83, 0x02, 0x43, 0x3F]
        // AVC Video Descriptor (tag 0x28, length 4): Constrained High/Baseline flags
        let avcDesc: [UInt8] = [0x28, 0x04, 0x42, 0xC0, 0x29, 0x3F]

        var body: [UInt8] = [
            0x00, 0x01, // program_number = 1
            0xC1,       // version=0, current_next=1
            0x00, 0x00, // section=0, last_section=0
            UInt8(0xE0 | ((Self.videoPID >> 8) & 0x1F)),
            UInt8(Self.videoPID & 0xFF), // PCR_PID = videoPID (0x1011)
            0xF0, 0x00, // program_info_length = 0
            // Stream 1: H.264 Video (0x1B)
            0x1B,
            UInt8(0xE0 | ((Self.videoPID >> 8) & 0x1F)),
            UInt8(Self.videoPID & 0xFF),
            UInt8(0xF0 | ((avcDesc.count >> 8) & 0x0F)),
            UInt8(avcDesc.count & 0xFF)
        ]
        body.append(contentsOf: avcDesc)
        // Stream 2: Audio (PID 0x1100) — ISO/IEC 13818-7 ADTS AAC (0x0F) or WFD LPCM (0x83)
        if useAAC {
            body.append(contentsOf: [
                0x0F,
                UInt8(0xE0 | ((Self.audioPID >> 8) & 0x1F)),
                UInt8(Self.audioPID & 0xFF),
                0xF0, 0x00
            ])
        } else {
            body.append(contentsOf: [
                0x83,
                UInt8(0xE0 | ((Self.audioPID >> 8) & 0x1F)),
                UInt8(Self.audioPID & 0xFF),
                UInt8(0xF0 | ((lpcmDesc.count >> 8) & 0x0F)),
                UInt8(lpcmDesc.count & 0xFF)
            ])
            body.append(contentsOf: lpcmDesc)
        }

        let secLen = body.count + 4 // + CRC32
        var section: [UInt8] = [
            0x02, // table_id = PMT
            UInt8(0xB0 | ((secLen >> 8) & 0x0F)),
            UInt8(secLen & 0xFF)
        ]
        section.append(contentsOf: body)
        let crc = Self.crc32MPEG2(section[...])
        section.append(UInt8((crc >> 24) & 0xFF))
        section.append(UInt8((crc >> 16) & 0xFF))
        section.append(UInt8((crc >> 8) & 0xFF))
        section.append(UInt8(crc & 0xFF))

        var pkt = [UInt8](repeating: 0xFF, count: Self.tsPacketSize)
        pkt[0] = 0x47
        pkt[1] = UInt8(0x40 | ((Self.pmtPID >> 8) & 0x1F))
        pkt[2] = UInt8(Self.pmtPID & 0xFF)
        pkt[3] = 0x10 | (ccPMT & 0x0F)
        ccPMT = (ccPMT + 1) & 0x0F
        pkt[4] = 0x00
        for (i, b) in section.enumerated() { pkt[5 + i] = b }
        return pkt
    }

    private static func encodePTS(_ pts90k: UInt64) -> [UInt8] {
        let p = pts90k & 0x1_FFFF_FFFF
        return [
            UInt8(0x21 | (((p >> 30) & 0x07) << 1)),
            UInt8((p >> 22) & 0xFF),
            UInt8(0x01 | (((p >> 15) & 0x7F) << 1)),
            UInt8((p >> 7) & 0xFF),
            UInt8(0x01 | ((p & 0x7F) << 1))
        ]
    }

    private static func encodePCR(_ pcr90k: UInt64) -> [UInt8] {
        let base = pcr90k & 0x1_FFFF_FFFF
        return [
            UInt8((base >> 25) & 0xFF),
            UInt8((base >> 17) & 0xFF),
            UInt8((base >> 9) & 0xFF),
            UInt8((base >> 1) & 0xFF),
            UInt8(((base & 0x01) << 7) | 0x7E),
            0x00
        ]
    }

    /// Write an H.264 Annex-B Access Unit (must already start with AUD + SPS/PPS on IDR).
    func writeVideoAccessUnit(_ annexB: Data, pts90k: UInt64, isKeyframe: Bool) {
        lock.lock()
        defer { lock.unlock() }
        if isKeyframe || (videoFramesSent % 30 == 0) {
            writePATAndPMT(pts90k: pts90k)
        }
        videoFramesSent += 1

        var pes = [UInt8]()
        pes.reserveCapacity(14 + annexB.count)
        pes.append(contentsOf: [0x00, 0x00, 0x01, 0xE0]) // Video stream 0
        pes.append(contentsOf: [0x00, 0x00])             // Unbounded PES packet length (legal for video in TS)
        pes.append(0x80)                                 // Marker bits
        pes.append(0x80)                                 // PTS only
        pes.append(0x05)                                 // PES header data length
        pes.append(contentsOf: Self.encodePTS(pts90k))
        pes.append(contentsOf: annexB)

        packetizePES(pes, pid: Self.videoPID, cc: &ccVideo, pts90k: pts90k, writePCR: true, randomAccess: isKeyframe)
        flushRTP(pts90k: pts90k)
    }

    /// Write an ISO/IEC 13818-7 ADTS AAC-LC audio frame (48 kHz stereo, stream_type 0x0F, stream_id 0xC0).
    func writeAudioAAC(_ adtsFrame: Data, pts90k: UInt64) {
        guard !adtsFrame.isEmpty else { return }
        lock.lock()
        defer { lock.unlock() }

        let pesLen = 3 + 5 + adtsFrame.count
        var pes = [UInt8]()
        pes.reserveCapacity(6 + pesLen)
        pes.append(contentsOf: [0x00, 0x00, 0x01, 0xC0]) // Audio stream 0
        pes.append(UInt8((pesLen >> 8) & 0xFF))
        pes.append(UInt8(pesLen & 0xFF))
        pes.append(0x80)
        pes.append(0x80) // PTS only
        pes.append(0x05)
        pes.append(contentsOf: Self.encodePTS(pts90k))
        pes.append(contentsOf: adtsFrame)

        packetizePES(pes, pid: Self.audioPID, cc: &ccAudio, pts90k: pts90k, writePCR: false, randomAccess: false)
        flushRTP(pts90k: pts90k)
    }

    /// Write 48 kHz 16-bit big-endian stereo LPCM audio (WFD R1 Table 4-13: 4-byte private header + 960 bytes = 5ms/frame).
    func writeAudioLPCM(_ pcmBE: Data, pts90k: UInt64) {
        guard !pcmBE.isEmpty else { return }
        lock.lock()
        defer { lock.unlock() }
        let frameBytes = 960
        let numFrames = max(1, min(6, pcmBE.count / frameBytes))
        let subHeader: [UInt8] = [0xA0, UInt8(numFrames), 0x00, 0x00]
        let payloadLen = subHeader.count + pcmBE.count
        let pesLen = 3 + 5 + payloadLen

        var pes = [UInt8]()
        pes.reserveCapacity(6 + pesLen)
        pes.append(contentsOf: [0x00, 0x00, 0x01, 0xBD]) // Private Stream 1
        pes.append(UInt8((pesLen >> 8) & 0xFF))
        pes.append(UInt8(pesLen & 0xFF))
        pes.append(0x80)
        pes.append(0x80) // PTS only
        pes.append(0x05)
        pes.append(contentsOf: Self.encodePTS(pts90k))
        pes.append(contentsOf: subHeader)
        pes.append(contentsOf: pcmBE)

        packetizePES(pes, pid: Self.audioPID, cc: &ccAudio, pts90k: pts90k, writePCR: false, randomAccess: false)
        flushRTP(pts90k: pts90k)
    }

    private func packetizePES(_ pes: [UInt8], pid: UInt16, cc: inout UInt8, pts90k: UInt64, writePCR: Bool, randomAccess: Bool) {
        var offset = 0
        var first = true

        while offset < pes.count {
            var pkt = [UInt8](repeating: 0xFF, count: Self.tsPacketSize)
            pkt[0] = 0x47
            pkt[1] = UInt8((first ? 0x40 : 0x00) | Int((pid >> 8) & 0x1F))
            pkt[2] = UInt8(pid & 0xFF)

            let remaining = pes.count - offset
            let needPCR = first && writePCR

            if needPCR {
                // Adaptation field with PCR (1 byte flags + 6 bytes PCR = 7 bytes -> total adapt field = 8 bytes)
                let maxPayload = Self.tsPacketSize - 4 - 8 // 176
                let payloadLen = min(remaining, maxPayload)
                let stuffing = maxPayload - payloadLen
                let adaptLen = 7 + stuffing

                pkt[3] = 0x30 | (cc & 0x0F) // adapt + payload
                pkt[4] = UInt8(adaptLen)
                pkt[5] = (randomAccess ? 0x40 : 0x00) | 0x10 // RAI + PCR flag
                let pcr = Self.encodePCR(pts90k)
                for i in 0..<6 { pkt[6 + i] = pcr[i] }
                let payloadStart = 5 + adaptLen
                for i in 0..<payloadLen { pkt[payloadStart + i] = pes[offset + i] }
                offset += payloadLen
            } else if remaining < Self.tsPacketSize - 4 {
                let adaptTotal = (Self.tsPacketSize - 4) - remaining
                pkt[3] = 0x30 | (cc & 0x0F)
                pkt[4] = UInt8(adaptTotal - 1)
                if adaptTotal > 1 {
                    pkt[5] = 0x00 // flags
                }
                let payloadStart = 4 + adaptTotal
                for i in 0..<remaining { pkt[payloadStart + i] = pes[offset + i] }
                offset += remaining
            } else {
                pkt[3] = 0x10 | (cc & 0x0F) // payload only
                let payloadLen = Self.tsPacketSize - 4
                for i in 0..<payloadLen { pkt[4 + i] = pes[offset + i] }
                offset += payloadLen
            }

            cc = (cc + 1) & 0x0F
            first = false
            emitTSPacket(pkt, pts90k: pts90k)
        }
    }
}
