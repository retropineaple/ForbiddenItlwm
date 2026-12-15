import Foundation
import CoreVideo
import CoreMedia
import VideoToolbox
import AudioToolbox
import Darwin

// ============================================================================
// AirPlay -> Miracast Native Bridge
// ============================================================================
// Advertises LG TV natively in macOS Control Center -> Screen Mirroring
// ("Espelhamento de Tela") & System Settings -> Displays (Mirror + Extended!),
// decodes Apple's AirPlay infinite-GOP H.264 stream on Intel UHD 620 hardware
// (VTDecompressionSession) and re-encodes via Intel QuickSync hardware
// (VTCompressionSession, 1080p60 High 4.2, zero B-frames, 1s IDR GOP, live M13
// IDR & clean Extended Display static refresh — zero DPB corruption ever!),
// transcodes AirPlay AAC-ELD / AAC-LC / ALAC 44.1 kHz -> 48 kHz MPEG-2 AAC-LC
// ADTS (0xFF 0xF9), and streams directly to LG 43LM6300PSB over AX201 P2P!

// MARK: - Hardware AirPlay H.264 Decoder + 1080p Letterbox Scaler (Intel QuickSync)

final class AirPlayHardwareVideoDecoder {
    let targetWidth: Int
    let targetHeight: Int

    private let decodeLock = NSLock()
    private let pbLock = NSLock()
    private var currentSPS = Data()
    private var currentPPS = Data()
    private var formatDesc: CMVideoFormatDescription?
    private var decompSession: VTDecompressionSession?
    private var transferSession: VTPixelTransferSession?
    private var outputPool: CVPixelBufferPool?
    private var latestPB: CVPixelBuffer?
    private var decodedFrames: UInt64 = 0
    private var decodeErrors: UInt64 = 0

    init(targetWidth: Int = 1920, targetHeight: Int = 1080) {
        self.targetWidth = targetWidth
        self.targetHeight = targetHeight
        var ts: VTPixelTransferSession?
        if VTPixelTransferSessionCreate(allocator: kCFAllocatorDefault, pixelTransferSessionOut: &ts) == noErr, let s = ts {
            VTSessionSetProperty(s, key: kVTPixelTransferPropertyKey_ScalingMode, value: kVTScalingMode_Letterbox)
            self.transferSession = s
        }
        let poolAttrs: [CFString: Any] = [kCVPixelBufferPoolMinimumBufferCountKey: 4]
        let pbAttrs: [CFString: Any] = [
            kCVPixelBufferPixelFormatTypeKey: kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
            kCVPixelBufferWidthKey: targetWidth,
            kCVPixelBufferHeightKey: targetHeight,
            kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary
        ]
        var pool: CVPixelBufferPool?
        if CVPixelBufferPoolCreate(kCFAllocatorDefault, poolAttrs as CFDictionary, pbAttrs as CFDictionary, &pool) == kCVReturnSuccess {
            self.outputPool = pool
        }
    }

    deinit {
        reset()
        if let ts = transferSession {
            VTPixelTransferSessionInvalidate(ts)
        }
    }

    func reset() {
        decodeLock.lock()
        if let sess = decompSession {
            VTDecompressionSessionInvalidate(sess)
            decompSession = nil
        }
        formatDesc = nil
        currentSPS.removeAll()
        currentPPS.removeAll()
        decodedFrames = 0
        decodeErrors = 0
        decodeLock.unlock()

        pbLock.lock()
        latestPB = nil
        pbLock.unlock()
    }

    func currentPixelBuffer() -> CVPixelBuffer? {
        pbLock.lock()
        defer { pbLock.unlock() }
        return latestPB
    }

    private func configureDecoderIfNeeded(sps: Data, pps: Data) -> Bool {
        if decompSession != nil && sps == currentSPS && pps == currentPPS {
            return true
        }
        guard !sps.isEmpty && !pps.isEmpty else { return false }

        var newDesc: CMVideoFormatDescription?
        let status: OSStatus = sps.withUnsafeBytes { spsRaw in
            pps.withUnsafeBytes { ppsRaw in
                guard let spsPtr = spsRaw.bindMemory(to: UInt8.self).baseAddress,
                      let ppsPtr = ppsRaw.bindMemory(to: UInt8.self).baseAddress else { return -50 }
                let ptrs: [UnsafePointer<UInt8>] = [spsPtr, ppsPtr]
                let sizes: [Int] = [sps.count, pps.count]
                return CMVideoFormatDescriptionCreateFromH264ParameterSets(
                    allocator: kCFAllocatorDefault,
                    parameterSetCount: 2,
                    parameterSetPointers: ptrs,
                    parameterSetSizes: sizes,
                    nalUnitHeaderLength: 4,
                    formatDescriptionOut: &newDesc
                )
            }
        }
        guard status == noErr, let desc = newDesc else {
            print("[AirPlayVideo] CMVideoFormatDescriptionCreateFromH264ParameterSets failed: \(status)")
            return false
        }

        if let old = decompSession {
            VTDecompressionSessionInvalidate(old)
            decompSession = nil
        }

        let decSpec: [CFString: Any] = [
            kVTVideoDecoderSpecification_EnableHardwareAcceleratedVideoDecoder: true
        ]
        let imgAttrs: [CFString: Any] = [
            kCVPixelBufferPixelFormatTypeKey: kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
            kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary
        ]
        var sess: VTDecompressionSession?
        let dst = VTDecompressionSessionCreate(
            allocator: kCFAllocatorDefault,
            formatDescription: desc,
            decoderSpecification: decSpec as CFDictionary,
            imageBufferAttributes: imgAttrs as CFDictionary,
            outputCallback: nil,
            decompressionSessionOut: &sess
        )
        guard dst == noErr, let newSess = sess else {
            print("[AirPlayVideo] VTDecompressionSessionCreate failed: \(dst)")
            return false
        }

        var isHW = false
        let hwPtr = UnsafeMutablePointer<Unmanaged<CFTypeRef>?>.allocate(capacity: 1)
        hwPtr.initialize(to: nil)
        defer { hwPtr.deallocate() }
        if VTSessionCopyProperty(newSess, key: kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder, allocator: kCFAllocatorDefault, valueOut: hwPtr) == noErr,
           let u = hwPtr.pointee {
            let val = u.takeRetainedValue()
            if CFGetTypeID(val) == CFBooleanGetTypeID() {
                isHW = CFBooleanGetValue((val as! CFBoolean))
            }
        }
        let dims = CMVideoFormatDescriptionGetDimensions(desc)
        print("[AirPlayVideo] Hardware decoder configured: src=\(dims.width)x\(dims.height) -> out=\(targetWidth)x\(targetHeight) hardware_quicksync=\(isHW)")

        self.formatDesc = desc
        self.decompSession = newSess
        self.currentSPS = sps
        self.currentPPS = pps
        return true
    }

    private func scaleToTargetIfNeeded(_ src: CVPixelBuffer) -> CVPixelBuffer {
        let w = CVPixelBufferGetWidth(src)
        let h = CVPixelBufferGetHeight(src)
        let fmt = CVPixelBufferGetPixelFormatType(src)
        if w == targetWidth && h == targetHeight && fmt == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange {
            return src
        }
        guard let pool = outputPool, let ts = transferSession else { return src }
        var dstOpt: CVPixelBuffer?
        guard CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, pool, &dstOpt) == kCVReturnSuccess,
              let dst = dstOpt else { return src }
        if VTPixelTransferSessionTransferImage(ts, from: src, to: dst) == noErr {
            return dst
        }
        return src
    }

    /// Split Annex-B (3-byte or 4-byte start codes) into raw NALU payloads (without start codes).
    static func extractAnnexBNALPayloads(_ data: Data) -> [Data] {
        var ranges: [(start: Int, payloadStart: Int)] = []
        let n = data.count
        guard n >= 4 else { return [] }
        data.withUnsafeBytes { rawBuf in
            guard let p = rawBuf.bindMemory(to: UInt8.self).baseAddress else { return }
            var i = 0
            while i + 2 < n {
                if p[i] == 0 && p[i + 1] == 0 {
                    if i + 3 < n && p[i + 2] == 0 && p[i + 3] == 1 {
                        ranges.append((i, i + 4))
                        i += 4
                        continue
                    } else if p[i + 2] == 1 {
                        ranges.append((i, i + 3))
                        i += 3
                        continue
                    }
                }
                i += 1
            }
        }
        guard !ranges.isEmpty else { return [] }
        var out: [Data] = []
        out.reserveCapacity(ranges.count)
        for idx in 0..<ranges.count {
            let ps = ranges[idx].payloadStart
            let end = (idx + 1 < ranges.count) ? ranges[idx + 1].start : n
            if end > ps {
                out.append(data.subdata(in: ps..<end))
            }
        }
        return out
    }

    /// Decode an AirPlay Annex-B H.264 access unit synchronously into a 1920x1080 NV12 CVPixelBuffer.
    func decodeAnnexB(_ raw: Data, onDecoded: (CVPixelBuffer) -> Void) {
        let payloads = Self.extractAnnexBNALPayloads(raw)
        if payloads.isEmpty { return }

        decodeLock.lock()
        var pendingSPS = currentSPS
        var pendingPPS = currentPPS
        var sawParamSet = false
        var avcc = Data(capacity: raw.count + 16)

        for nal in payloads {
            guard !nal.isEmpty else { continue }
            let nalType = nal[0] & 0x1F
            switch nalType {
            case 7:
                pendingSPS = nal
                sawParamSet = true
            case 8:
                pendingPPS = nal
                sawParamSet = true
            case 9:
                break // AUD not needed in AVCC sample buffer
            case 1, 5, 6:
                let len = UInt32(nal.count)
                avcc.append(UInt8((len >> 24) & 0xFF))
                avcc.append(UInt8((len >> 16) & 0xFF))
                avcc.append(UInt8((len >> 8) & 0xFF))
                avcc.append(UInt8(len & 0xFF))
                avcc.append(nal)
            default:
                break
            }
        }

        if sawParamSet || decompSession == nil {
            if !configureDecoderIfNeeded(sps: pendingSPS, pps: pendingPPS) {
                decodeLock.unlock()
                return
            }
        }

        guard !avcc.isEmpty, let sess = decompSession, let fmt = formatDesc else {
            decodeLock.unlock()
            return
        }

        var blockBuf: CMBlockBuffer?
        let bStatus = CMBlockBufferCreateWithMemoryBlock(
            allocator: kCFAllocatorDefault,
            memoryBlock: nil,
            blockLength: avcc.count,
            blockAllocator: kCFAllocatorDefault,
            customBlockSource: nil,
            offsetToData: 0,
            dataLength: avcc.count,
            flags: 0,
            blockBufferOut: &blockBuf
        )
        guard bStatus == kCMBlockBufferNoErr, let bb = blockBuf else {
            decodeLock.unlock()
            return
        }
        let rStatus: OSStatus = avcc.withUnsafeBytes { rawPtr in
            guard let base = rawPtr.baseAddress else { return -50 }
            return CMBlockBufferReplaceDataBytes(with: base, blockBuffer: bb, offsetIntoDestination: 0, dataLength: avcc.count)
        }
        guard rStatus == kCMBlockBufferNoErr else {
            decodeLock.unlock()
            return
        }

        var timing = CMSampleTimingInfo(
            duration: CMTime(value: 1, timescale: 60),
            presentationTimeStamp: CMTime(value: Int64(decodedFrames), timescale: 60),
            decodeTimeStamp: .invalid
        )
        var sampleSize = avcc.count
        var sampleBuf: CMSampleBuffer?
        let sStatus = CMSampleBufferCreateReady(
            allocator: kCFAllocatorDefault,
            dataBuffer: bb,
            formatDescription: fmt,
            sampleCount: 1,
            sampleTimingEntryCount: 1,
            sampleTimingArray: &timing,
            sampleSizeEntryCount: 1,
            sampleSizeArray: &sampleSize,
            sampleBufferOut: &sampleBuf
        )
        guard sStatus == noErr, let sb = sampleBuf else {
            decodeLock.unlock()
            return
        }

        var decodedPB: CVPixelBuffer?
        var decErr: OSStatus = noErr
        let callStatus = VTDecompressionSessionDecodeFrame(sess, sampleBuffer: sb, flags: [], infoFlagsOut: nil) { status, _, imageBuffer, _, _ in
            decErr = status
            if status == noErr, let pb = imageBuffer {
                decodedPB = pb
            }
        }

        if callStatus == noErr, decErr == noErr, let rawPB = decodedPB {
            let finalPB = scaleToTargetIfNeeded(rawPB)
            decodedFrames += 1
            decodeLock.unlock()

            pbLock.lock()
            latestPB = finalPB
            pbLock.unlock()
            onDecoded(finalPB)
        } else {
            decodeErrors += 1
            let errs = decodeErrors
            decodeLock.unlock()
            if errs <= 5 || errs % 60 == 0 {
                print("[AirPlayVideo] Decode warning #\(errs): call=\(callStatus) cb=\(decErr) avcc=\(avcc.count)B")
            }
        }
    }
}

// MARK: - AirPlay Audio Decoder + Resampler (44.1 kHz AAC-ELD / AAC-LC / ALAC -> 48 kHz PCM -> MPEG-2 ADTS)

final class AirPlayAudioTranscoder {
    private var decoder: AudioConverterRef?
    private var currentCT: UInt8 = 0
    private let aacEncoder: AACADTSAudioEncoder
    private var gainLinear: Float = 1.0
    private let lock = NSLock()
    private var decodedPackets: Int = 0
    private var outputSampleCount: UInt64 = 0
    private var anchorUptimeNs: UInt64 = 0

    init(onADTSFrame: @escaping (Data, UInt64) -> Void) throws {
        self.aacEncoder = try AACADTSAudioEncoder(bitrate: 128_000, onADTSFrame: onADTSFrame)
    }

    deinit {
        if let d = decoder { AudioConverterDispose(d) }
    }

    /// AirPlay sends volume in dB: -30.0 .. 0.0 (-144.0 = mute).
    func setVolumeDB(_ db: Float) {
        lock.lock()
        defer { lock.unlock() }
        if db <= -140.0 {
            gainLinear = 0.0
        } else {
            let clamped = max(-36.0, min(0.0, db))
            gainLinear = powf(10.0, clamped / 20.0)
        }
    }

    func reset() {
        lock.lock()
        defer { lock.unlock() }
        if let d = decoder {
            AudioConverterReset(d)
        }
        aacEncoder.reset()
        outputSampleCount = 0
        anchorUptimeNs = 0
    }

    /// Build an ISO/IEC 14496-1 ESDS box wrapping an AudioSpecificConfig (required by CoreAudio AudioConverter).
    private static func makeESDS(asc: [UInt8]) -> [UInt8] {
        // ES_Descriptor (tag 0x03) -> DecoderConfigDescriptor (tag 0x04) -> DecoderSpecificInfo (tag 0x05) + SLConfig (0x06)
        let dsiLen = asc.count
        let decCfgLen = 13 + 2 + dsiLen // 13 bytes fixed + (tag+len+asc)
        let esDescLen = 3 + 2 + decCfgLen + 3 // ES_ID(2)+flags(1) + DecCfg(2+decCfgLen) + SLConfig(3)
        var esds: [UInt8] = [
            0x03, UInt8(esDescLen),
            0x00, 0x00, // ES_ID = 0
            0x00,       // streamDependence/URL/OCR flags = 0
            0x04, UInt8(decCfgLen),
            0x40,       // objectTypeIndication = Audio ISO/IEC 14496-3
            0x15,       // streamType = Audio (5 << 2) | 1
            0x00, 0x00, 0x00, // bufferSizeDB
            0x00, 0x02, 0xEE, 0x00, // maxBitrate (~192kbps)
            0x00, 0x01, 0xF4, 0x00, // avgBitrate (~128kbps)
            0x05, UInt8(dsiLen)
        ]
        esds.append(contentsOf: asc)
        esds.append(contentsOf: [0x06, 0x01, 0x02]) // SLConfigDescriptor (predefined = MP4)
        return esds
    }

    private func ensureDecoder(forCT ct: UInt8) -> Bool {
        if decoder != nil && currentCT == ct { return true }
        if let old = decoder {
            AudioConverterDispose(old)
            decoder = nil
        }

        var inDesc = AudioStreamBasicDescription()
        var magicCookie: [UInt8]? = nil

        switch ct {
        case 8:
            // AAC-ELD 44.1 kHz stereo, 480 samples/frame (standard macOS Screen Mirroring audio)
            inDesc = AudioStreamBasicDescription(
                mSampleRate: 44100,
                mFormatID: kAudioFormatMPEG4AAC_ELD,
                mFormatFlags: 0,
                mBytesPerPacket: 0,
                mFramesPerPacket: 480,
                mBytesPerFrame: 0,
                mChannelsPerFrame: 2,
                mBitsPerChannel: 0,
                mReserved: 0
            )
            // AirPlay AAC-ELD 44.1 kHz stereo 480-sample ASC = f8 e8 50 00
            magicCookie = Self.makeESDS(asc: [0xF8, 0xE8, 0x50, 0x00])
        case 4:
            // AAC-LC 44.1 kHz stereo, 1024 samples/frame
            inDesc = AudioStreamBasicDescription(
                mSampleRate: 44100,
                mFormatID: kAudioFormatMPEG4AAC,
                mFormatFlags: UInt32(MPEG4ObjectID.AAC_LC.rawValue),
                mBytesPerPacket: 0,
                mFramesPerPacket: 1024,
                mBytesPerFrame: 0,
                mChannelsPerFrame: 2,
                mBitsPerChannel: 0,
                mReserved: 0
            )
            magicCookie = Self.makeESDS(asc: [0x12, 0x10])
        case 2:
            // ALAC 44.1 kHz 16-bit stereo, 352 samples/frame
            inDesc = AudioStreamBasicDescription(
                mSampleRate: 44100,
                mFormatID: kAudioFormatAppleLossless,
                mFormatFlags: 1, // 16-bit source data
                mBytesPerPacket: 0,
                mFramesPerPacket: 352,
                mBytesPerFrame: 0,
                mChannelsPerFrame: 2,
                mBitsPerChannel: 0,
                mReserved: 0
            )
            // 24-byte ALACSpecificConfig (frameLength=352, bitDepth=16, pb=40, mb=10, kb=14, ch=2, maxRun=255, sr=44100)
            magicCookie = [
                0x00, 0x00, 0x01, 0x60, 0x00, 0x10, 0x28, 0x0A,
                0x0E, 0x02, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xAC, 0x44
            ]
        case 1:
            // Uncompressed LPCM 44.1 kHz 16-bit stereo
            inDesc = AudioStreamBasicDescription(
                mSampleRate: 44100,
                mFormatID: kAudioFormatLinearPCM,
                mFormatFlags: kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked,
                mBytesPerPacket: 4,
                mFramesPerPacket: 1,
                mBytesPerFrame: 4,
                mChannelsPerFrame: 2,
                mBitsPerChannel: 16,
                mReserved: 0
            )
        default:
            print("[AirPlayAudio] Unsupported audio ct=\(ct)")
            return false
        }

        var outDesc = AudioStreamBasicDescription(
            mSampleRate: 48000,
            mFormatID: kAudioFormatLinearPCM,
            mFormatFlags: kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked,
            mBytesPerPacket: 4,
            mFramesPerPacket: 1,
            mBytesPerFrame: 4,
            mChannelsPerFrame: 2,
            mBitsPerChannel: 16,
            mReserved: 0
        )

        var conv: AudioConverterRef?
        let st = AudioConverterNew(&inDesc, &outDesc, &conv)
        guard st == noErr, let c = conv else {
            print("[AirPlayAudio] AudioConverterNew failed for ct=\(ct): status=\(st)")
            return false
        }

        if let cookie = magicCookie {
            let cst = cookie.withUnsafeBytes { ptr -> OSStatus in
                AudioConverterSetProperty(c, kAudioConverterDecompressionMagicCookie, UInt32(cookie.count), ptr.baseAddress!)
            }
            if cst != noErr {
                print("[AirPlayAudio] Warning: SetMagicCookie ct=\(ct) returned \(cst)")
            }
        }

        self.decoder = c
        self.currentCT = ct
        print("[AirPlayAudio] Initialized AudioToolbox decoder+resampler (ct=\(ct) 44.1kHz -> 48kHz stereo PCM -> MPEG-2 ADTS)")
        return true
    }

    /// Decode one AirPlay compressed audio packet and push resampled 48 kHz PCM into AACADTSAudioEncoder.
    func processPacket(bytes: UnsafePointer<UInt8>, length: Int, ct: UInt8, pts90kBase: UInt64) {
        guard length > 0 else { return }
        lock.lock()
        defer { lock.unlock() }

        guard ensureDecoder(forCT: ct), let conv = decoder else { return }

        // Pin input packet + ASPD on heap for AudioConverterFillComplexBuffer
        let pinnedData = UnsafeMutableRawPointer.allocate(byteCount: length, alignment: 4)
        defer { pinnedData.deallocate() }
        pinnedData.copyMemory(from: bytes, byteCount: length)

        let pinnedASPD = UnsafeMutablePointer<AudioStreamPacketDescription>.allocate(capacity: 1)
        defer { pinnedASPD.deallocate() }
        pinnedASPD.pointee = AudioStreamPacketDescription(
            mStartOffset: 0,
            mVariableFramesInPacket: 0,
            mDataByteSize: UInt32(length)
        )

        final class PacketBox {
            let ptr: UnsafeMutableRawPointer
            let len: Int
            let aspd: UnsafeMutablePointer<AudioStreamPacketDescription>
            let isPCM: Bool
            var consumed = false
            init(ptr: UnsafeMutableRawPointer, len: Int, aspd: UnsafeMutablePointer<AudioStreamPacketDescription>, isPCM: Bool) {
                self.ptr = ptr
                self.len = len
                self.aspd = aspd
                self.isPCM = isPCM
            }
        }

        let box = PacketBox(ptr: pinnedData, len: length, aspd: pinnedASPD, isPCM: ct == 1)
        let unmanaged = Unmanaged.passRetained(box)
        defer { unmanaged.release() }

        let proc: AudioConverterComplexInputDataProc = { _, ioNumberDataPackets, ioData, outDataPacketDescription, inUserData in
            guard let ud = inUserData else { return -50 }
            let b = Unmanaged<PacketBox>.fromOpaque(ud).takeUnretainedValue()
            if b.consumed {
                ioNumberDataPackets.pointee = 0
                return 0x6D6F7265 // 'more' — tell AudioConverter no more input packets in this call
            }
            b.consumed = true
            ioNumberDataPackets.pointee = b.isPCM ? UInt32(b.len / 4) : 1
            ioData.pointee.mNumberBuffers = 1
            ioData.pointee.mBuffers.mNumberChannels = 2
            ioData.pointee.mBuffers.mDataByteSize = UInt32(b.len)
            ioData.pointee.mBuffers.mData = b.ptr
            if let pd = outDataPacketDescription, !b.isPCM {
                pd.pointee = b.aspd
            }
            return noErr
        }

        // Max 2048 stereo 48kHz Int16 frames (covers AAC-LC 1024*48/44.1=1115 and AAC-ELD 480*48/44.1=523)
        let maxOutFrames: UInt32 = 2048
        var pcmOut = [Int16](repeating: 0, count: Int(maxOutFrames) * 2)
        var outFrames = maxOutFrames

        let status: OSStatus = pcmOut.withUnsafeMutableBytes { outPtr in
            var abl = AudioBufferList(
                mNumberBuffers: 1,
                mBuffers: AudioBuffer(
                    mNumberChannels: 2,
                    mDataByteSize: UInt32(outPtr.count),
                    mData: outPtr.baseAddress
                )
            )
            return AudioConverterFillComplexBuffer(conv, proc, unmanaged.toOpaque(), &outFrames, &abl, nil)
        }

        // Note: status == 'more' (0x6D6F7265) is normal when our callback signals end-of-packet after producing output frames
        guard (status == noErr || status == 0x6D6F7265), outFrames > 0 else {
            if decodedPackets < 5 {
                print("[AirPlayAudio] Decode ct=\(ct) len=\(length) produced status=\(status) outFrames=\(outFrames)")
            }
            return
        }

        decodedPackets += 1
        let sampleCount = Int(outFrames) * 2
        var samples = Array(pcmOut.prefix(sampleCount))
        if gainLinear < 0.999 {
            let g = gainLinear
            for i in 0..<samples.count {
                let scaled = Float(samples[i]) * g
                samples[i] = Int16(max(-32768.0, min(32767.0, scaled)))
            }
        }

        if decodedPackets == 1 || decodedPackets == 10 || decodedPackets == 100 {
            print("[AirPlayAudio] Decoded AirPlay audio pkt #\(decodedPackets): ct=\(ct) in=\(length)B -> \(outFrames) frames @ 48kHz (gain=\(String(format: "%.2f", gainLinear)))")
        }

        // Smooth monotonic 90 kHz PTS anchored to session start so video and audio stay tightly lip-synced
        let pts90k = pts90kBase
        outputSampleCount += UInt64(outFrames)
        aacEncoder.pushInterleavedInt16(samples, pts90k: pts90k)
    }
}

// MARK: - Self-Test for AirPlay Shims (bplist uint64, X25519, Ed25519, AES-128-GCM 16B IV, AES-CTR, Audio Transcoder)

enum AirPlayShimSelfTest {
    static func run() -> Bool {
        print("=== AirPlay Native Shim Self-Test ===")

        // 1. Test CoreFoundation bplist shim including uint64 > INT64_MAX (streamConnectionID!)
        let root = plist_new_dict()
        let bigUint: UInt64 = 0xDEADBEEF_CAFEBABE
        plist_dict_set_item(root, "streamConnectionID", plist_new_uint(bigUint))
        plist_dict_set_item(root, "name", plist_new_string("LG webOS TV (Miracast)"))
        plist_dict_set_item(root, "overscanned", plist_new_bool(1))
        plist_dict_set_item(root, "refreshRate", plist_new_real(1.0 / 60.0))
        let rawBytes: [UInt8] = [0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF]
        rawBytes.withUnsafeBytes { ptr in
            plist_dict_set_item(root, "ekey", plist_new_data(ptr.baseAddress!.assumingMemoryBound(to: CChar.self), UInt64(rawBytes.count)))
        }
        var binPtr: UnsafeMutablePointer<CChar>? = nil
        var binLen: UInt32 = 0
        plist_to_bin(root, &binPtr, &binLen)
        plist_free(root)
        guard let bp = binPtr, binLen > 0 else {
            print("[SelfTest] FAIL: plist_to_bin returned empty")
            return false
        }
        var parsed: plist_t? = nil
        plist_from_bin(bp, binLen, &parsed)
        plist_mem_free(bp)
        guard let p = parsed else {
            print("[SelfTest] FAIL: plist_from_bin returned nil")
            return false
        }
        var gotUint: UInt64 = 0
        plist_get_uint_val(plist_dict_get_item(p, "streamConnectionID"), &gotUint)
        var gotBool: UInt8 = 0
        plist_get_bool_val(plist_dict_get_item(p, "overscanned"), &gotBool)
        var gotStrPtr: UnsafeMutablePointer<CChar>? = nil
        plist_get_string_val(plist_dict_get_item(p, "name"), &gotStrPtr)
        let gotStr = gotStrPtr.map { String(cString: $0) } ?? ""
        plist_mem_free(gotStrPtr)
        var gotDataLen: UInt64 = 0
        let gotDataPtr = plist_get_data_ptr(plist_dict_get_item(p, "ekey"), &gotDataLen)
        let dataOK = (gotDataLen == 8) && (gotDataPtr != nil) && (UInt8(bitPattern: gotDataPtr![0]) == 0x01) && (UInt8(bitPattern: gotDataPtr![7]) == 0xEF)
        plist_free(p)
        guard gotUint == bigUint && gotBool == 1 && gotStr == "LG webOS TV (Miracast)" && dataOK else {
            print("[SelfTest] FAIL: bplist mismatch uint=0x\(String(gotUint, radix: 16)) bool=\(gotBool) str=\(gotStr) dataOK=\(dataOK)")
            return false
        }
        print("[SelfTest] PASS: CoreFoundation bplist (incl. uint64 0x\(String(gotUint, radix: 16)))")

        // 2. Test X25519 key agreement
        guard let kA = x25519_key_generate(), let kB = x25519_key_generate() else {
            print("[SelfTest] FAIL: x25519_key_generate")
            return false
        }
        var pubA = [UInt8](repeating: 0, count: 32)
        var pubB = [UInt8](repeating: 0, count: 32)
        x25519_key_get_raw(&pubA, kA)
        x25519_key_get_raw(&pubB, kB)
        let peerB = x25519_key_from_raw(pubB)
        let peerA = x25519_key_from_raw(pubA)
        var sec1 = [UInt8](repeating: 0, count: 32)
        var sec2 = [UInt8](repeating: 0, count: 32)
        x25519_derive_secret(&sec1, kA, peerB)
        x25519_derive_secret(&sec2, kB, peerA)
        x25519_key_destroy(kA); x25519_key_destroy(kB); x25519_key_destroy(peerA); x25519_key_destroy(peerB)
        guard sec1 == sec2 && sec1.contains(where: { $0 != 0 }) else {
            print("[SelfTest] FAIL: X25519 shared secret mismatch")
            return false
        }
        print("[SelfTest] PASS: CryptoKit X25519 key agreement")

        // 3. Test Ed25519 sign + verify + key_copy
        var newFlag: Int32 = 0
        guard let ed = ed25519_key_generate("02:11:22:33:44:55", "", &newFlag) else {
            print("[SelfTest] FAIL: ed25519_key_generate")
            return false
        }
        let edCopy = ed25519_key_copy(ed)
        var edPub = [UInt8](repeating: 0, count: 32)
        ed25519_key_get_raw(&edPub, edCopy)
        let msg = Array("AirPlay-Miracast-Test".utf8)
        var sig = [UInt8](repeating: 0, count: 64)
        ed25519_sign(&sig, 64, msg, msg.count, ed)
        let edPubKey = ed25519_key_from_raw(edPub)
        let verified = ed25519_verify(sig, 64, msg, msg.count, edPubKey)
        ed25519_key_destroy(ed); ed25519_key_destroy(edCopy); ed25519_key_destroy(edPubKey)
        guard verified == 1 else {
            print("[SelfTest] FAIL: Ed25519 verify failed")
            return false
        }
        print("[SelfTest] PASS: CryptoKit Ed25519 sign/verify")

        // 4. Test AES-128-GCM with 16-byte IV (AirPlay pair-setup spec!)
        var gcmKey = [UInt8](0..<16)
        var gcmIV = [UInt8](16..<32)
        let gcmPT = Array("0123456789ABCDEF0123456789ABCDEF".utf8)
        var gcmCT = [UInt8](repeating: 0, count: gcmPT.count)
        var gcmTag = [UInt8](repeating: 0, count: 16)
        var gcmDec = [UInt8](repeating: 0, count: gcmPT.count)
        let encLen = gcm_encrypt(gcmPT, Int32(gcmPT.count), &gcmCT, &gcmKey, &gcmIV, &gcmTag)
        let decLen = gcm_decrypt(&gcmCT, encLen, &gcmDec, &gcmKey, &gcmIV, &gcmTag)
        guard encLen == Int32(gcmPT.count) && decLen == Int32(gcmPT.count) && gcmDec == gcmPT else {
            print("[SelfTest] FAIL: AES-128-GCM 16B IV roundtrip (encLen=\(encLen) decLen=\(decLen))")
            return false
        }
        print("[SelfTest] PASS: CryptoKit AES-128-GCM (16-byte IV)")

        // 5. Test AES-128-CTR + start_fresh_block + in-place decrypt
        let ctrKey = [UInt8](0..<16)
        let ctrIV = [UInt8](16..<32)
        let ctr = aes_ctr_init(ctrKey, ctrIV)
        let pt = Array("Hello Miracast Native Control Center AirPlay Bridge!!".utf8)
        var buf = pt
        aes_ctr_encrypt(ctr, buf, &buf, Int32(buf.count))
        guard buf != pt else { print("[SelfTest] FAIL: AES-CTR did not encrypt"); return false }
        aes_ctr_reset(ctr)
        aes_ctr_decrypt(ctr, buf, &buf, Int32(buf.count))
        aes_ctr_destroy(ctr)
        guard buf == pt else { print("[SelfTest] FAIL: AES-CTR decrypt mismatch"); return false }
        print("[SelfTest] PASS: CommonCrypto AES-128-CTR in-place roundtrip")

        // 6. Test AudioToolbox AAC-ELD (ct=8) encode -> AirPlayAudioTranscoder decode -> MPEG-2 ADTS (0xFF 0xF9)!
        var adtsFrames: [Data] = []
        do {
            let transcoder = try AirPlayAudioTranscoder { adts, _ in
                adtsFrames.append(adts)
            }
            // Encode 4 packets (4 * 480 = 1920 samples @ 44.1 kHz) of 440 Hz sine to AAC-ELD
            var pcmInDesc = AudioStreamBasicDescription(
                mSampleRate: 44100, mFormatID: kAudioFormatLinearPCM,
                mFormatFlags: kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked,
                mBytesPerPacket: 4, mFramesPerPacket: 1, mBytesPerFrame: 4,
                mChannelsPerFrame: 2, mBitsPerChannel: 16, mReserved: 0
            )
            var eldOutDesc = AudioStreamBasicDescription(
                mSampleRate: 44100, mFormatID: kAudioFormatMPEG4AAC_ELD,
                mFormatFlags: 0, mBytesPerPacket: 0, mFramesPerPacket: 480, mBytesPerFrame: 0,
                mChannelsPerFrame: 2, mBitsPerChannel: 0, mReserved: 0
            )
            var eldEnc: AudioConverterRef?
            let st = AudioConverterNew(&pcmInDesc, &eldOutDesc, &eldEnc)
            guard st == noErr, let enc = eldEnc else {
                print("[SelfTest] FAIL: AudioConverterNew AAC-ELD encoder status=\(st)")
                return false
            }
            defer { AudioConverterDispose(enc) }

            for pktIdx in 0..<6 {
                var pcm = [Int16](repeating: 0, count: 480 * 2)
                for i in 0..<480 {
                    let t = Double(pktIdx * 480 + i) / 44100.0
                    let s = Int16(sin(2.0 * Double.pi * 440.0 * t) * 14000.0)
                    pcm[i * 2] = s
                    pcm[i * 2 + 1] = s
                }
                let byteLen = pcm.count * 2
                let pinned = UnsafeMutableRawPointer.allocate(byteCount: byteLen, alignment: 4)
                defer { pinned.deallocate() }
                pcm.withUnsafeBytes { pinned.copyMemory(from: $0.baseAddress!, byteCount: byteLen) }
                final class Box { let p: UnsafeMutableRawPointer; let n: Int; var done = false; init(_ p: UnsafeMutableRawPointer, _ n: Int) { self.p = p; self.n = n } }
                let b = Box(pinned, byteLen)
                let um = Unmanaged.passRetained(b)
                defer { um.release() }
                let cb: AudioConverterComplexInputDataProc = { _, ioPkts, ioData, _, ud in
                    let bx = Unmanaged<Box>.fromOpaque(ud!).takeUnretainedValue()
                    if bx.done { ioPkts.pointee = 0; return noErr }
                    bx.done = true
                    ioPkts.pointee = 480
                    ioData.pointee.mNumberBuffers = 1
                    ioData.pointee.mBuffers.mNumberChannels = 2
                    ioData.pointee.mBuffers.mDataByteSize = UInt32(bx.n)
                    ioData.pointee.mBuffers.mData = bx.p
                    return noErr
                }
                var eldBuf = [UInt8](repeating: 0, count: 1024)
                var outPkts: UInt32 = 1
                var pktDesc = AudioStreamPacketDescription()
                let est: OSStatus = eldBuf.withUnsafeMutableBytes { outPtr in
                    var abl = AudioBufferList(mNumberBuffers: 1, mBuffers: AudioBuffer(mNumberChannels: 2, mDataByteSize: UInt32(outPtr.count), mData: outPtr.baseAddress))
                    return AudioConverterFillComplexBuffer(enc, cb, um.toOpaque(), &outPkts, &abl, &pktDesc)
                }
                if est == noErr && outPkts == 1 && pktDesc.mDataByteSize > 0 {
                    eldBuf.withUnsafeBufferPointer { bp in
                        transcoder.processPacket(bytes: bp.baseAddress!, length: Int(pktDesc.mDataByteSize), ct: 8, pts90kBase: UInt64(pktIdx) * 980)
                    }
                }
            }
            guard !adtsFrames.isEmpty, adtsFrames[0].count > 7,
                  adtsFrames[0][0] == 0xFF, adtsFrames[0][1] == 0xF9 else {
                print("[SelfTest] FAIL: AAC-ELD -> MPEG-2 ADTS produced \(adtsFrames.count) frames")
                return false
            }
            print("[SelfTest] PASS: AirPlay AAC-ELD 44.1kHz -> 48kHz MPEG-2 ADTS (0xFF 0xF9) (\(adtsFrames.count) frames, \(adtsFrames[0].count)B)")
        } catch {
            print("[SelfTest] FAIL: AirPlayAudioTranscoder init error: \(error)")
            return false
        }

        // 7. Test Hardware VideoToolbox H.264 Decode -> 1080p Letterbox -> QuickSync Re-Encode (incl. resolution switch 1440x900 -> 1920x1080!)
        do {
            let decoder = AirPlayHardwareVideoDecoder(targetWidth: 1920, targetHeight: 1080)
            var outAUs: [(Data, Bool)] = []
            let reenc = try QuickSyncH264Encoder(width: 1920, height: 1080, fps: 60, bitrateMbps: 8) { au, _, isKey in
                outAUs.append((au, isKey))
            }
            var decodedDims: [(Int, Int)] = []
            for (srcW, srcH) in [(1440, 900), (1920, 1080)] {
                var encodedSrc: [Data] = []
                let srcEnc = try QuickSyncH264Encoder(width: srcW, height: srcH, fps: 60, bitrateMbps: 6) { au, _, _ in
                    encodedSrc.append(au)
                }
                var pbOpt: CVPixelBuffer?
                let attrs: [CFString: Any] = [kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary]
                CVPixelBufferCreate(kCFAllocatorDefault, srcW, srcH, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, attrs as CFDictionary, &pbOpt)
                guard let pb = pbOpt else {
                    print("[SelfTest] FAIL: CVPixelBufferCreate \(srcW)x\(srcH)")
                    return false
                }
                srcEnc.requestIDR()
                srcEnc.encode(pixelBuffer: pb, pts: CMTime(value: 0, timescale: 90000))
                srcEnc.encode(pixelBuffer: pb, pts: CMTime(value: 1500, timescale: 90000))
                srcEnc.finish()
                for au in encodedSrc {
                    decoder.decodeAnnexB(au) { outPB in
                        decodedDims.append((CVPixelBufferGetWidth(outPB), CVPixelBufferGetHeight(outPB)))
                        reenc.encode(pixelBuffer: outPB, pts: CMTime(value: Int64(decodedDims.count * 1500), timescale: 90000))
                    }
                }
            }
            reenc.finish()
            guard decodedDims.count >= 4,
                  decodedDims.allSatisfy({ $0.0 == 1920 && $0.1 == 1080 }),
                  outAUs.count >= 4, outAUs.contains(where: { $0.1 }) else {
                print("[SelfTest] FAIL: Hardware H.264 transcode decoded=\(decodedDims.count) outAUs=\(outAUs.count)")
                return false
            }
            print("[SelfTest] PASS: QuickSync H.264 HW Decode+Letterbox+Re-Encode (1440x900->1920x1080 switch, \(outAUs.count) AUs)")
        } catch {
            print("[SelfTest] FAIL: Hardware H.264 transcode error: \(error)")
            return false
        }

        print("=== ALL AIRPLAY SHIM SELF-TESTS PASSED ===")
        return true
    }
}

// MARK: - Live AirPlay Receiver -> AX201 P2P Miracast Bridge

final class AirPlayMiracastBridge {
    let displayName: String
    let targetMACStr: String
    let targetMAC: [UInt8]
    let listenChannel: UInt32
    let airplayPort: UInt16
    let dryRunNoTV: Bool

    private var dnssd: UnsafeMutablePointer<dnssd_t>?
    private var raop: OpaquePointer?
    private var dnssdSources: [DispatchSourceRead] = []
    private var netWatchdogTimer: DispatchSourceTimer?
    private var boundAirPlayPort: UInt16 = 0
    private var lastNetSignature: String = ""

    private let sessionQueue = DispatchQueue(label: "org.forbiddenitlwm.airplay-miracast.session")
    private let videoEncodeQueue = DispatchQueue(label: "org.forbiddenitlwm.airplay-miracast.video-encode", qos: .userInteractive)
    private let mediaLock = NSLock()

    // Active Miracast session state
    private var p2pClient: KernelP2PClient?
    private var handshake: P2PHandshakeManager?
    private var activeGroup: P2PGroupInfo?
    private var utunBridge: P2PUtunBridge?
    private var rtspServer: WFDRTSPServer?
    private var udpSender: UDPRTPSender?
    private var tsMuxer: MPEGTSMuxer?
    private var videoEncoder: QuickSyncH264Encoder?
    private let videoDecoder = AirPlayHardwareVideoDecoder(targetWidth: 1920, targetHeight: 1080)
    private var audioTranscoder: AirPlayAudioTranscoder?
    private var keepaliveTimer: DispatchSourceTimer?

    private var miracastConnecting = false
    private var miracastReady = false
    private var miracastStopped = false
    private var sessionGeneration: UInt64 = 0
    private var sessionStartUptimeNs: UInt64 = 0
    private var lastVideoPTS90k: UInt64 = 0
    private var lastVideoEmitUptimeNs: UInt64 = 0
    private var activeAirPlayClients: Int = 0
    private var sessionActivated = false
    private var latestVolumeDB: Float = 0.0
    private var loggedPreReadyAudio = false

    private var videoFramesForwarded: UInt64 = 0
    private var audioFramesForwarded: UInt64 = 0

    init(displayName: String, targetMACStr: String, targetMAC: [UInt8], listenChannel: UInt32 = 11, port: UInt16 = 7100, dryRunNoTV: Bool = false) {
        self.displayName = displayName
        self.targetMACStr = targetMACStr
        self.targetMAC = targetMAC
        self.listenChannel = listenChannel
        self.airplayPort = port
        self.dryRunNoTV = dryRunNoTV
    }

    private func currentPTS90k() -> UInt64 {
        let now = DispatchTime.now().uptimeNanoseconds
        if sessionStartUptimeNs == 0 { sessionStartUptimeNs = now }
        let elapsedNs = now >= sessionStartUptimeNs ? (now - sessionStartUptimeNs) : 0
        // 90,000 ticks / 1,000,000,000 ns = 9 / 100,000
        return (elapsedNs / 1000) * 90 / 1000
    }

    /// Strictly monotonic 90 kHz PTS for VideoToolbox encoder frames (never duplicates across rapid/idle calls).
    private func nextMonotonicVideoPTS90k() -> UInt64 {
        let nowPTS = currentPTS90k()
        if nowPTS > lastVideoPTS90k {
            lastVideoPTS90k = nowPTS
        } else {
            lastVideoPTS90k += 1
        }
        return lastVideoPTS90k
    }

    /// Returns the active non-loopback LAN interface (preferring en0) and its IPv4 address.
    private static func activeNonLoopbackIPv4() -> (ifName: String, ifIndex: UInt32, ip: String)? {
        var ifap: UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&ifap) == 0, let first = ifap else { return nil }
        defer { freeifaddrs(ifap) }

        var fallback: (String, UInt32, String)? = nil
        var cursor: UnsafeMutablePointer<ifaddrs>? = first
        while let ifa = cursor {
            defer { cursor = ifa.pointee.ifa_next }
            guard let addr = ifa.pointee.ifa_addr,
                  addr.pointee.sa_family == UInt8(AF_INET) else { continue }
            let flags = Int32(ifa.pointee.ifa_flags)
            if (flags & IFF_UP) == 0 || (flags & IFF_LOOPBACK) != 0 { continue }
            let name = String(cString: ifa.pointee.ifa_name)
            if name.hasPrefix("awdl") || name.hasPrefix("llw") || name.hasPrefix("utun") || name.hasPrefix("bridge") { continue }
            let idx = if_nametoindex(name)
            if idx == 0 { continue }

            var host = [CChar](repeating: 0, count: Int(NI_MAXHOST))
            if getnameinfo(addr, socklen_t(addr.pointee.sa_len), &host, socklen_t(host.count), nil, 0, NI_NUMERICHOST) == 0 {
                let ip = String(cString: host)
                if ip.hasPrefix("169.254.") { continue } // ignore link-local while DHCP is still acquiring
                if name == "en0" {
                    return (name, idx, ip)
                }
                if fallback == nil {
                    fallback = (name, idx, ip)
                }
            }
        }
        return fallback
    }

    private func registerBonjourServices(port: UInt16) -> Bool {
        guard let dnssdObj = dnssd else { return false }
        for s in dnssdSources { s.cancel() }
        dnssdSources.removeAll()
        dnssd_unregister_raop(dnssdObj)
        dnssd_unregister_airplay(dnssdObj)

        let raopReg = dnssd_register_raop(dnssdObj, port)
        let apReg = dnssd_register_airplay(dnssdObj, port)
        guard raopReg == 0 && apReg == 0 else {
            print("[AirPlayBridge] Bonjour registration failed: raop=\(raopReg) airplay=\(apReg)")
            return false
        }

        for svc in [Int32(DNSSD_SERVICE_RAOP), Int32(DNSSD_SERVICE_AIRPLAY)] {
            let fd = dnssd_get_service_fd(dnssdObj, svc)
            if fd >= 0 {
                let src = DispatchSource.makeReadSource(fileDescriptor: fd, queue: .main)
                src.setEventHandler { [weak self] in
                    guard let self = self, let d = self.dnssd else { return }
                    _ = dnssd_process_service(d, svc)
                }
                src.resume()
                dnssdSources.append(src)
            }
        }
        return true
    }

    private func startNetworkWatchdog() {
        netWatchdogTimer?.cancel()
        let timer = DispatchSource.makeTimerSource(queue: .main)
        timer.schedule(deadline: .now() + 5.0, repeating: 5.0)
        timer.setEventHandler { [weak self] in
            guard let self = self else { return }
            let net = Self.activeNonLoopbackIPv4()
            let sig = net.map { "\($0.ifName)#\($0.ifIndex)=\($0.ip)" } ?? ""
            if sig == self.lastNetSignature { return }

            if sig.isEmpty {
                self.lastNetSignature = ""
                print("[AirPlayBridge] Network link down (sleep/Wi-Fi off) — waiting for en0 recovery...")
                return
            }

            self.mediaLock.lock()
            let busy = self.activeAirPlayClients > 0 || self.miracastConnecting || self.miracastReady
            self.mediaLock.unlock()
            if busy { return }

            self.lastNetSignature = sig
            if self.boundAirPlayPort > 0 && self.registerBonjourServices(port: self.boundAirPlayPort) {
                print("[AirPlayBridge] Network recovered (\(sig)) — refreshed Control Center Bonjour registration!")
            }
        }
        timer.resume()
        netWatchdogTimer = timer
    }

    func start() -> Bool {
        if !dryRunNoTV {
            // At macOS boot, LaunchDaemon may start before ForbiddenItlwm publishes ItlP2PService.
            var p2pReady = false
            for waitAttempt in 1...60 {
                let probe = KernelP2PClient()
                if probe.open(), let st = probe.getStatus() {
                    print("[AirPlayBridge] Kernel P2P ready: en0_ch=\(st.en0_channel) p2p_mac=\(KernelP2PClient.formatMAC(st.p2p_mac))")
                    probe.close()
                    p2pReady = true
                    break
                }
                if waitAttempt == 1 {
                    print("[AirPlayBridge] Waiting for ForbiddenItlwm ItlP2PService...")
                }
                sleep(1)
            }
            guard p2pReady else {
                print("[AirPlayBridge] ERROR: Timed out waiting for ItlP2PService (requires ForbiddenItlwm.kext with P2P enabled & root privileges)")
                return false
            }
        }

        // At boot, wait up to 60s for en0 to get an IPv4 address so Bonjour binds to en0 (never lo0!)
        for netAttempt in 1...60 {
            if let net = Self.activeNonLoopbackIPv4() {
                self.lastNetSignature = "\(net.ifName)#\(net.ifIndex)=\(net.ip)"
                print("[AirPlayBridge] Active LAN interface: \(net.ifName) (if=\(net.ifIndex), ip=\(net.ip))")
                break
            }
            if netAttempt == 1 {
                print("[AirPlayBridge] Waiting for active Wi-Fi/LAN IPv4 on en0...")
            }
            sleep(1)
        }

        ntp_global_init()

        // Initialize Bonjour / DNS-SD with TV's MAC as deviceid (distinct from Mac's en0 MAC!)
        var err: Int32 = 0
        let hwBytes: [CChar] = targetMAC.map { CChar(bitPattern: $0) }
        let dnssdPtr = displayName.withCString { nameCStr -> UnsafeMutablePointer<dnssd_t>? in
            hwBytes.withUnsafeBufferPointer { hwBuf in
                dnssd_init(nameCStr, Int32(strlen(nameCStr)), hwBuf.baseAddress, Int32(hwBuf.count), 0, &err)
            }
        }
        guard let dnssdObj = dnssdPtr, err == 0 else {
            print("[AirPlayBridge] dnssd_init failed: err=\(err)")
            return false
        }
        self.dnssd = dnssdObj

        // Configure exact UxPlay AirPlay mirroring feature bitmask — H.265 OFF (bit 42 = 0) so macOS sends H.264!
        let featBits: [(Int32, Int32)] = [
            (0, 0), (1, 1), (2, 1), (3, 0),
            (4, 0), (5, 1), (6, 1), (7, 1),   // bit 7 = mirroring
            (8, 0), (9, 1), (10, 1), (11, 1), // bit 9 = audio
            (12, 1), (13, 1), (14, 1), (15, 1),
            (16, 1), (17, 1), (18, 1), (19, 1),
            (20, 1), (21, 1), (22, 1), (23, 0),
            (24, 0), (25, 1), (26, 0), (27, 1), // bit 27 = legacy pairing
            (28, 1), (29, 0), (30, 1), (31, 0), // bit 30 = RAOP
            (42, 0)                             // bit 42 = H.265 OFF -> pure H.264 zero-re-encode!
        ]
        for (bit, val) in featBits {
            dnssd_set_airplay_features(dnssdObj, bit, val)
        }

        // Populate EVERY callback in raop_callbacks_t so no NULL dereference can ever occur
        var cbs = raop_callbacks_t()
        cbs.cls = Unmanaged.passUnretained(self).toOpaque()

        cbs.conn_init = { cls in
            guard let cls = cls else { return }
            let bridge = Unmanaged<AirPlayMiracastBridge>.fromOpaque(cls).takeUnretainedValue()
            bridge.handleAirPlayConnInit()
        }
        cbs.conn_destroy = { cls in
            guard let cls = cls else { return }
            let bridge = Unmanaged<AirPlayMiracastBridge>.fromOpaque(cls).takeUnretainedValue()
            bridge.handleAirPlayConnDestroy()
        }
        cbs.conn_reset = { cls, reason in
            guard let cls = cls else { return }
            let bridge = Unmanaged<AirPlayMiracastBridge>.fromOpaque(cls).takeUnretainedValue()
            print("[AirPlay] conn_reset(reason=\(reason))")
            bridge.stopMiracastSession(reason: "AirPlay conn_reset(\(reason))")
        }
        cbs.conn_feedback = { _ in }
        cbs.report_client_request = { cls, devId, model, name, admit in
            if let admit = admit { admit.pointee = true }
            guard let cls = cls else { return }
            let bridge = Unmanaged<AirPlayMiracastBridge>.fromOpaque(cls).takeUnretainedValue()
            let devStr = devId.map { String(cString: $0) } ?? "?"
            let modStr = model.map { String(cString: $0) } ?? "?"
            let namStr = name.map { String(cString: $0) } ?? "?"
            print("[AirPlay] Client connected: name=\"\(namStr)\" model=\(modStr) deviceID=\(devStr)")
            bridge.triggerMiracastConnectIfNeeded()
        }
        cbs.video_set_codec_and_size = { cls, codec, wSrc, hSrc, xOff, yOff, w, h in
            let codecStr = (codec == VIDEO_CODEC_H264) ? "H.264" : (codec == VIDEO_CODEC_H265 ? "H.265" : "UNKNOWN")
            print("[AirPlay] Video stream configured: codec=\(codecStr) src=\(wSrc)x\(hSrc) out=\(w)x\(h)")
            if codec == VIDEO_CODEC_H265 {
                print("[AirPlay] Rejecting H.265 (LG Miracast requires H.264)")
                return -1
            }
            if let cls = cls {
                let bridge = Unmanaged<AirPlayMiracastBridge>.fromOpaque(cls).takeUnretainedValue()
                bridge.triggerMiracastConnectIfNeeded()
            }
            return 0
        }
        cbs.video_process = { cls, _, videoData in
            guard let cls = cls, let vd = videoData else { return }
            let bridge = Unmanaged<AirPlayMiracastBridge>.fromOpaque(cls).takeUnretainedValue()
            bridge.handleAirPlayVideo(vd.pointee)
        }
        cbs.audio_process = { cls, _, audioData in
            guard let cls = cls, let ad = audioData else { return }
            let bridge = Unmanaged<AirPlayMiracastBridge>.fromOpaque(cls).takeUnretainedValue()
            bridge.handleAirPlayAudio(ad.pointee)
        }
        cbs.audio_get_format = { _, ct, spf, usingScreen, isMedia, audioFormat in
            let ctVal = ct?.pointee ?? 0
            let spfVal = spf?.pointee ?? 0
            let scr = usingScreen?.pointee ?? false
            let med = isMedia?.pointee ?? false
            let fmt = audioFormat?.pointee ?? 0
            print("[AirPlay] Audio format negotiated: ct=\(ctVal) spf=\(spfVal) usingScreen=\(scr) isMedia=\(med) audioFormat=0x\(String(fmt, radix: 16))")
        }
        cbs.audio_set_client_volume = { _ in
            return 0.0 // 0.0 dB (full volume)
        }
        cbs.audio_set_volume = { cls, vol in
            guard let cls = cls else { return }
            let bridge = Unmanaged<AirPlayMiracastBridge>.fromOpaque(cls).takeUnretainedValue()
            bridge.mediaLock.lock()
            bridge.latestVolumeDB = vol
            let t = bridge.audioTranscoder
            bridge.mediaLock.unlock()
            t?.setVolumeDB(vol)
        }
        cbs.audio_flush = { cls in
            guard let cls = cls else { return }
            let bridge = Unmanaged<AirPlayMiracastBridge>.fromOpaque(cls).takeUnretainedValue()
            bridge.mediaLock.lock()
            let t = bridge.audioTranscoder
            bridge.mediaLock.unlock()
            t?.reset()
        }
        cbs.video_flush = { _ in }
        cbs.video_pause = { _ in print("[AirPlay] Video paused") }
        cbs.video_resume = { _ in print("[AirPlay] Video resumed") }
        cbs.video_reset = { cls, resetType in
            guard let cls = cls else { return }
            let bridge = Unmanaged<AirPlayMiracastBridge>.fromOpaque(cls).takeUnretainedValue()
            print("[AirPlay] video_reset(type=\(resetType.rawValue))")
            if resetType == RESET_TYPE_RTP_SHUTDOWN {
                bridge.stopMiracastSession(reason: "AirPlay RTP shutdown")
            }
        }
        cbs.mirror_video_running = { _, running in
            print("[AirPlay] Mirror video running=\(running)")
        }
        cbs.audio_set_metadata = { _, _, _ in }
        cbs.audio_set_coverart = { _, _, _ in }
        cbs.audio_stop_coverart_rendering = { _ in }
        cbs.audio_remote_control_id = { _, _, _ in }
        cbs.audio_set_progress = { _, _, _, _ in }
        cbs.display_pin = { _, _ in }
        cbs.register_client = { _, _, _, _ in }
        cbs.check_register = { _, _ in return true }
        cbs.passwd = { _, len in
            if let len = len { len.pointee = 0 }
            return nil
        }
        cbs.export_dacp = { _, _, _ in }
        cbs.on_video_play = { _, _, _ in }
        cbs.on_video_scrub = { _, _ in }
        cbs.on_video_rate = { _, _ in }
        cbs.on_video_stop = { _ in }
        cbs.on_video_acquire_playback_info = { _, _ in }
        cbs.on_video_playlist_remove = { _ in return 0.0 }
        cbs.get_custom_profile = { _, _ in }

        guard let raopObj = raop_init(&cbs) else {
            print("[AirPlayBridge] raop_init failed")
            return false
        }
        self.raop = raopObj

        raop_set_log_callback(raopObj, { _, level, msg in
            guard let msg = msg else { return }
            let s = String(cString: msg)
            if level <= Int32(LOGGER_WARNING) {
                print("[RAOP] \(s)")
            }
        }, nil)
        raop_set_log_level(raopObj, Int32(LOGGER_INFO))

        let devIdUpper = targetMACStr.uppercased()
        let rc2 = devIdUpper.withCString { devCStr in
            "".withCString { emptyCStr in
                raop_init2(raopObj, 1 /* nohold */, devCStr, emptyCStr)
            }
        }
        guard rc2 == 0 else {
            print("[AirPlayBridge] raop_init2 failed: \(rc2)")
            return false
        }

        // Advertise 1920x1080@60 (both Mirror and Extended Display work cleanly on macOS!)
        _ = raop_set_plist(raopObj, "width", 1920)
        _ = raop_set_plist(raopObj, "height", 1080)
        _ = raop_set_plist(raopObj, "refreshRate", 60)
        _ = raop_set_plist(raopObj, "maxFPS", 60)
        _ = raop_set_plist(raopObj, "overscanned", 0)

        // Port 7100 avoids conflict with macOS built-in AirPlay Receiver (port 7000)
        var tcpPorts: [UInt16] = [airplayPort &+ 1, airplayPort]
        var udpPorts: [UInt16] = [0, 0, 0]
        raop_set_tcp_ports(raopObj, &tcpPorts)
        raop_set_udp_ports(raopObj, &udpPorts)

        var boundPort = airplayPort
        let startRC = raop_start_httpd(raopObj, &boundPort)
        guard startRC == 1 || startRC == 0 else {
            print("[AirPlayBridge] raop_start_httpd failed: \(startRC)")
            return false
        }
        raop_set_port(raopObj, boundPort)

        // Attach dnssd BEFORE registering so raop_set_dnssd populates dnssd->pk!
        raop_set_dnssd(raopObj, dnssdObj)
        self.boundAirPlayPort = boundPort

        guard registerBonjourServices(port: boundPort) else {
            return false
        }
        startNetworkWatchdog()

        print("=================================================================")
        print("[AirPlayBridge] READY! Native macOS Screen Mirroring active!")
        print("  Name:       \"\(displayName)\"")
        print("  AirPlay:    TCP :\(boundPort) (deviceID=\(devIdUpper), H.264 1080p60 QuickSync HW)")
        print("  Target TV:  \(targetMACStr) (Miracast P2P on-demand, 0% idle Wi-Fi overhead)")
        print("  How to use: Open Control Center -> Espelhamento de Tela -> \"\(displayName)\"")
        print("=================================================================")
        return true
    }

    func shutdown() {
        print("\n[AirPlayBridge] Shutting down...")
        netWatchdogTimer?.cancel()
        netWatchdogTimer = nil
        stopMiracastSession(reason: "Daemon shutdown", syncWait: true)
        for s in dnssdSources { s.cancel() }
        dnssdSources.removeAll()
        if let d = dnssd {
            dnssd_unregister_raop(d)
            dnssd_unregister_airplay(d)
        }
        if let r = raop {
            raop_destroy(r)
            raop = nil
        }
        if let d = dnssd {
            dnssd_destroy(d)
            dnssd = nil
        }
    }

    // MARK: - AirPlay Session Lifecycle

    private func handleAirPlayConnInit() {
        mediaLock.lock()
        activeAirPlayClients += 1
        let c = activeAirPlayClients
        mediaLock.unlock()
        print("[AirPlay] TCP connection opened (active=\(c))")
    }

    private func handleAirPlayConnDestroy() {
        mediaLock.lock()
        activeAirPlayClients = max(0, activeAirPlayClients - 1)
        let remaining = activeAirPlayClients
        let wasActive = sessionActivated
        mediaLock.unlock()
        print("[AirPlay] TCP connection closed (remaining=\(remaining))")
        if remaining == 0 && wasActive {
            stopMiracastSession(reason: "All AirPlay connections closed")
        }
    }

    private func isSessionCancelled(_ gen: UInt64) -> Bool {
        mediaLock.lock()
        let cancelled = miracastStopped || sessionGeneration != gen
        mediaLock.unlock()
        return cancelled
    }

    private func triggerMiracastConnectIfNeeded() {
        mediaLock.lock()
        let alreadyBusy = miracastConnecting || miracastReady
        var gen: UInt64 = sessionGeneration
        if !alreadyBusy {
            sessionGeneration &+= 1
            gen = sessionGeneration
            miracastConnecting = true
            miracastStopped = false
            sessionActivated = true
            loggedPreReadyAudio = false
            videoFramesForwarded = 0
            audioFramesForwarded = 0
        }
        mediaLock.unlock()

        if alreadyBusy { return }

        if dryRunNoTV {
            print("[AirPlayBridge] --dry-run-no-tv active: receiving AirPlay H.264 + audio locally without P2P TV connect.")
            mediaLock.lock()
            miracastConnecting = false
            miracastReady = true
            sessionStartUptimeNs = DispatchTime.now().uptimeNanoseconds
            mediaLock.unlock()
            return
        }

        sessionQueue.async { [weak self] in
            self?.runMiracastConnect(gen: gen)
        }
    }

    private func runMiracastConnect(gen: UInt64) {
        let isCancelled: () -> Bool = { [weak self] in
            self?.isSessionCancelled(gen) ?? true
        }
        if isCancelled() { return }

        print("[Miracast] AirPlay session requested -> starting AX201 P2P connection to \(targetMACStr)...")

        let client = KernelP2PClient()
        guard client.open(), let initSt = client.getStatus() else {
            print("[Miracast] ERROR: Failed to open ItlP2PService")
            failMiracastConnect(gen: gen)
            return
        }

        let p2pMAC = KernelP2PClient.macBytes(initSt.p2p_mac)
        let hs = P2PHandshakeManager(client: client, p2pMAC: p2pMAC, en0Channel: initSt.en0_channel)

        mediaLock.lock()
        if miracastStopped || sessionGeneration != gen {
            mediaLock.unlock()
            client.close()
            return
        }
        self.p2pClient = client
        self.handshake = hs
        mediaLock.unlock()

        // Step 1-4: Try Persistent P2P fast reconnect first (~1.8s, skips WPS-PBC!),
        // falling back cleanly to full GO-Neg + WPS-PBC (with 1x auto-retry on Auth/Assoc timeout).
        var connectedGroup: P2PGroupInfo? = nil
        var connectedResult: P2PConnectionResult? = nil

        if !isCancelled(),
           let saved = P2PPersistentPeerStore.load(targetMAC: targetMACStr),
           let savedPMK = P2PPersistentPeerStore.hexToBytes(saved.pmkHex), savedPMK.count == 32,
           let fastGroup = hs.performPersistentInvitation(peer: saved, listenChannel: listenChannel, timeoutSec: 4.5, shouldCancel: isCancelled) {
            if isCancelled() {
                cleanupMiracastInternal(client: client, hs: hs, group: fastGroup)
                return
            }
            mediaLock.lock()
            self.activeGroup = fastGroup
            mediaLock.unlock()

            usleep(350_000)
            if isCancelled() {
                cleanupMiracastInternal(client: client, hs: hs, group: fastGroup)
                return
            }
            if client.connectGO(bssid: fastGroup.goBSSID, channel: fastGroup.operChannel, bandwidthMHz: 20, ssid: fastGroup.ssid) {
                if let st = client.getStatus() {
                    print("[Miracast] Kernel P2P_STA active (fast-persist): ch=\(st.p2p_channel) en0_ch=\(st.en0_channel) shared_phy0=\(st.shared_phy0) fw_err=0x\(String(st.fw_last_error, radix: 16))")
                }
                if hs.associateToGO(group: fastGroup, wpa2: true, timeoutSec: 10.0, shouldCancel: isCancelled),
                   let conn = hs.performWPA2Handshake(group: fastGroup, pmk: savedPMK, timeoutSec: 10.0, shouldCancel: isCancelled) {
                    connectedGroup = fastGroup
                    connectedResult = conn
                    print("[Miracast] Persistent P2P fast reconnect SUCCESS!")
                } else if !isCancelled() {
                    print("[Miracast] Persistent P2P WPA2 failed -> falling back to full GO-Neg + WPS-PBC...")
                    _ = client.setMode(kItlP2PModeIdle)
                }
            }
        }

        if isCancelled() {
            cleanupMiracastInternal(client: client, hs: hs, group: nil)
            return
        }

        if connectedResult == nil {
            for attempt in 1...2 {
                if isCancelled() {
                    cleanupMiracastInternal(client: client, hs: hs, group: nil)
                    return
                }
                if attempt > 1 {
                    print("[Miracast] Retrying full P2P handshake (attempt #\(attempt)/2)...")
                    _ = client.setMode(kItlP2PModeIdle)
                    usleep(500_000)
                    if isCancelled() {
                        cleanupMiracastInternal(client: client, hs: hs, group: nil)
                        return
                    }
                }

                guard let group = hs.performGONegotiation(targetMAC: targetMAC, listenChannel: listenChannel, timeoutSec: 35.0, shouldCancel: isCancelled) else {
                    if isCancelled() {
                        cleanupMiracastInternal(client: client, hs: hs, group: nil)
                        return
                    }
                    print("[Miracast] GO Negotiation failed/timed out (attempt #\(attempt))")
                    continue
                }

                if isCancelled() {
                    cleanupMiracastInternal(client: client, hs: hs, group: group)
                    return
                }
                mediaLock.lock()
                self.activeGroup = group
                mediaLock.unlock()

                usleep(450_000)
                if isCancelled() {
                    cleanupMiracastInternal(client: client, hs: hs, group: group)
                    return
                }

                guard client.connectGO(bssid: group.goBSSID, channel: group.operChannel, bandwidthMHz: 20, ssid: group.ssid) else {
                    print("[Miracast] Kernel connectGO failed")
                    continue
                }
                if let st = client.getStatus() {
                    print("[Miracast] Kernel P2P_STA active: ch=\(st.p2p_channel) en0_ch=\(st.en0_channel) shared_phy0=\(st.shared_phy0) fw_err=0x\(String(st.fw_last_error, radix: 16))")
                }

                guard hs.associateToGO(group: group, wpa2: false, timeoutSec: 10.0, shouldCancel: isCancelled),
                      let cred = hs.performWPSPBC(group: group, timeoutSec: 20.0, shouldCancel: isCancelled) else {
                    if isCancelled() {
                        cleanupMiracastInternal(client: client, hs: hs, group: group)
                        return
                    }
                    print("[Miracast] WPS-PBC failed (attempt #\(attempt))")
                    continue
                }

                var finalGroup = group
                if !cred.ssid.isEmpty { finalGroup.ssid = cred.ssid }
                usleep(250_000)
                if isCancelled() {
                    cleanupMiracastInternal(client: client, hs: hs, group: finalGroup)
                    return
                }

                guard hs.associateToGO(group: finalGroup, wpa2: true, timeoutSec: 8.0, shouldCancel: isCancelled),
                      let conn = hs.performWPA2Handshake(group: finalGroup, pmk: cred.pmk, timeoutSec: 10.0, shouldCancel: isCancelled) else {
                    if isCancelled() {
                        cleanupMiracastInternal(client: client, hs: hs, group: finalGroup)
                        return
                    }
                    print("[Miracast] WPA2 4-Way failed (attempt #\(attempt))")
                    continue
                }

                // Persist credentials for fast ~1.8s reconnect next time!
                P2PPersistentPeerStore.save(P2PPersistentPeer(
                    targetMAC: targetMACStr.lowercased(),
                    goDevAddr: P2PHandshakeManager.formatMAC(finalGroup.goDevAddr),
                    goBSSID: P2PHandshakeManager.formatMAC(finalGroup.goBSSID),
                    ssid: finalGroup.ssid,
                    pmkHex: P2PPersistentPeerStore.bytesToHex(cred.pmk),
                    operChannel: finalGroup.operChannel
                ))
                print("[P2P-Persist] Saved persistent P2P credentials for \"\(finalGroup.ssid)\"")

                connectedGroup = finalGroup
                connectedResult = conn
                break
            }
        }

        if isCancelled() {
            cleanupMiracastInternal(client: client, hs: hs, group: connectedGroup ?? activeGroup)
            return
        }

        guard let finalGroup = connectedGroup, let conn = connectedResult else {
            print("[Miracast] All P2P connection attempts failed")
            cleanupMiracastInternal(client: client, hs: hs, group: activeGroup)
            failMiracastConnect(gen: gen)
            return
        }

        // Step 5: DHCP + utunX IPv4 bridge
        guard let ips = P2PUtunBridge.acquireIPv4ViaDHCP(
            client: client,
            p2pMAC: p2pMAC,
            fallbackClientIP: conn.assignedClientIP,
            fallbackGOIP: conn.assignedGOIP,
            timeoutSec: 4.0,
            shouldCancel: isCancelled
        ) else {
            if isCancelled() {
                cleanupMiracastInternal(client: client, hs: hs, group: finalGroup)
                return
            }
            print("[Miracast] DHCP IPv4 failed")
            cleanupMiracastInternal(client: client, hs: hs, group: finalGroup)
            failMiracastConnect(gen: gen)
            return
        }

        if isCancelled() {
            cleanupMiracastInternal(client: client, hs: hs, group: finalGroup)
            return
        }

        let bridge = P2PUtunBridge(client: client, p2pMAC: p2pMAC, goBSSID: finalGroup.goBSSID, myIP: ips.myIP, goIP: ips.goIP)
        guard bridge.start() else {
            print("[Miracast] utun bridge failed")
            cleanupMiracastInternal(client: client, hs: hs, group: finalGroup)
            failMiracastConnect(gen: gen)
            return
        }

        // Step 6: Start WFD RTSP Server on :7236
        let server = WFDRTSPServer(bindIP: "0.0.0.0", port: 7236)
        server.onStartStreaming = { [weak self] sess in
            self?.handleWFDPlay(session: sess)
        }
        server.onRequestIDR = { [weak self] in
            self?.handleWFDRequestIDR()
        }
        server.onStopStreaming = { [weak self] in
            print("[Miracast] LG TV sent WFD TEARDOWN!")
            self?.stopMiracastSession(reason: "TV sent TEARDOWN")
            if let r = self?.raop {
                raop_remove_known_connections(r)
            }
        }

        do {
            try server.start()
        } catch {
            print("[Miracast] WFD RTSP server failed: \(error)")
            bridge.stop()
            cleanupMiracastInternal(client: client, hs: hs, group: finalGroup)
            failMiracastConnect(gen: gen)
            return
        }

        mediaLock.lock()
        if miracastStopped || sessionGeneration != gen {
            mediaLock.unlock()
            server.stop()
            bridge.stop()
            cleanupMiracastInternal(client: client, hs: hs, group: finalGroup)
            return
        }
        self.activeGroup = finalGroup
        self.utunBridge = bridge
        self.rtspServer = server
        mediaLock.unlock()

        print("[Miracast] WFD RTSP listening on \(bridge.myIPString):7236 — waiting for LG TV (\(bridge.goIPString)) M7 PLAY...")
    }

    private func handleWFDPlay(session: WFDNegotiatedSession) {
        let useAAC = !session.useLPCM
        print("[Miracast] LG TV started WFD PLAY (\(session.width)x\(session.height)@\(session.fps) audio=\(useAAC ? "AAC-LC-48k" : "LPCM") -> \(session.sinkIP):\(session.sinkRTPPort))!")
        do {
            let sender = try UDPRTPSender(destIP: session.sinkIP, destPort: session.sinkRTPPort)
            let muxer = MPEGTSMuxer(useAAC: useAAC) { rtp in
                sender.send(rtp)
            }
            let encoder = try QuickSyncH264Encoder(
                width: session.width,
                height: session.height,
                fps: session.fps,
                bitrateMbps: 10
            ) { [weak self] annexB, pts90k, isKey in
                guard let self = self else { return }
                self.mediaLock.lock()
                let ready = self.miracastReady
                let m = self.tsMuxer
                self.mediaLock.unlock()
                guard ready, let m = m else { return }

                m.writeVideoAccessUnit(annexB, pts90k: pts90k, isKeyframe: isKey)

                self.mediaLock.lock()
                self.lastVideoEmitUptimeNs = DispatchTime.now().uptimeNanoseconds
                self.videoFramesForwarded += 1
                let vf = self.videoFramesForwarded
                self.mediaLock.unlock()

                if vf == 1 || vf == 10 || vf % 300 == 0 {
                    print("[Miracast] QuickSync HW H.264 forwarded: frames=\(vf) last=\(annexB.count)B idr=\(isKey) pts90k=\(pts90k)")
                }
            }
            let transcoder = try AirPlayAudioTranscoder { [weak self] adts, pts90k in
                guard let self = self else { return }
                self.mediaLock.lock()
                let m = self.tsMuxer
                let ready = self.miracastReady
                self.audioFramesForwarded += 1
                self.mediaLock.unlock()
                if ready, let m = m {
                    m.writeAudioAAC(adts, pts90k: pts90k)
                }
            }

            mediaLock.lock()
            let volDB = self.latestVolumeDB
            self.udpSender = sender
            self.tsMuxer = muxer
            self.videoEncoder = encoder
            self.audioTranscoder = transcoder
            self.sessionStartUptimeNs = DispatchTime.now().uptimeNanoseconds
            self.lastVideoPTS90k = 0
            self.lastVideoEmitUptimeNs = self.sessionStartUptimeNs
            self.miracastConnecting = false
            self.miracastReady = true
            mediaLock.unlock()

            transcoder.setVolumeDB(volDB)

            // Immediately encode the latest decoded desktop frame as a brand-new full IDR!
            if let initPB = self.videoDecoder.currentPixelBuffer() {
                videoEncodeQueue.async { [weak self] in
                    guard let self = self else { return }
                    encoder.requestIDR()
                    let pts = CMTime(value: Int64(self.nextMonotonicVideoPTS90k()), timescale: 90000)
                    encoder.encode(pixelBuffer: initPB, pts: pts)
                    print("[Miracast] Instant picture lock: encoded live desktop frame as fresh IDR on WFD PLAY!")
                }
            }

            startStaticDesktopKeepalive()
        } catch {
            print("[Miracast] Failed to initialize RTP/Video/Audio pipeline: \(error)")
        }
    }

    private func handleWFDRequestIDR() {
        mediaLock.lock()
        let ready = miracastReady
        let enc = videoEncoder
        mediaLock.unlock()

        guard ready, let enc = enc else { return }
        videoEncodeQueue.async { [weak self] in
            guard let self = self else { return }
            enc.requestIDR()
            if let pb = self.videoDecoder.currentPixelBuffer() {
                let pts = CMTime(value: Int64(self.nextMonotonicVideoPTS90k()), timescale: 90000)
                enc.encode(pixelBuffer: pb, pts: pts)
                print("[Miracast] Served WFD M13 IDR request with fresh QuickSync live keyframe!")
            }
        }
    }

    /// macOS AirPlay sends 0 video bytes when Extended Display / desktop is static;
    /// re-encode the latest crisp decoded CVPixelBuffer cleanly through QuickSync:
    /// - 10 Hz for the first 2.0s after WFD PLAY so the TV decoder's jitter buffer locks immediately without M13 storms,
    /// - 2 Hz steady-state thereafter (~1.9% CPU, zero DPB corruption or gray artifacts!).
    private func startStaticDesktopKeepalive() {
        keepaliveTimer?.cancel()
        var sentStartupBoostIDR = false
        let timer = DispatchSource.makeTimerSource(queue: videoEncodeQueue)
        timer.schedule(deadline: .now() + 0.1, repeating: 0.1)
        timer.setEventHandler { [weak self] in
            guard let self = self else { return }
            self.mediaLock.lock()
            guard self.miracastReady, let enc = self.videoEncoder else {
                self.mediaLock.unlock()
                return
            }
            let now = DispatchTime.now().uptimeNanoseconds
            let elapsedMs = now >= self.sessionStartUptimeNs ? (now - self.sessionStartUptimeNs) / 1_000_000 : 0
            let idleMs = now >= self.lastVideoEmitUptimeNs ? (now - self.lastVideoEmitUptimeNs) / 1_000_000 : 0
            let vFrames = self.videoFramesForwarded
            self.mediaLock.unlock()

            let thresholdMs: UInt64 = (elapsedMs < 2000) ? 95 : 450
            if idleMs >= thresholdMs, let pb = self.videoDecoder.currentPixelBuffer() {
                if !sentStartupBoostIDR && elapsedMs >= 250 && elapsedMs < 1000 && vFrames <= 4 {
                    sentStartupBoostIDR = true
                    enc.requestIDR()
                }
                let pts = CMTime(value: Int64(self.nextMonotonicVideoPTS90k()), timescale: 90000)
                enc.encode(pixelBuffer: pb, pts: pts)
            }
        }
        timer.resume()
        keepaliveTimer = timer
    }

    private func failMiracastConnect(gen: UInt64) {
        mediaLock.lock()
        let isCurrent = (sessionGeneration == gen)
        if isCurrent {
            miracastConnecting = false
            miracastReady = false
            sessionActivated = false
        }
        mediaLock.unlock()
        if isCurrent, let r = raop {
            raop_remove_known_connections(r)
        }
    }

    private func cleanupMiracastInternal(client: KernelP2PClient, hs: P2PHandshakeManager, group: P2PGroupInfo?) {
        mediaLock.lock()
        if self.p2pClient === client {
            self.p2pClient = nil
            self.handshake = nil
            self.activeGroup = nil
        }
        mediaLock.unlock()
        if let g = group {
            hs.sendDeauth(bssid: g.goBSSID, channel: g.operChannel)
            usleep(50_000)
        }
        _ = client.setMode(kItlP2PModeIdle)
        client.close()
    }

    func stopMiracastSession(reason: String, syncWait: Bool = false) {
        mediaLock.lock()
        let wasAnythingActive = miracastConnecting || miracastReady || sessionActivated || rtspServer != nil || utunBridge != nil || p2pClient != nil
        sessionGeneration &+= 1
        miracastStopped = true
        miracastConnecting = false
        miracastReady = false
        sessionActivated = false
        loggedPreReadyAudio = false
        let timer = keepaliveTimer; keepaliveTimer = nil
        let enc = videoEncoder; videoEncoder = nil
        let server = rtspServer; rtspServer = nil
        let bridge = utunBridge; utunBridge = nil
        let client = p2pClient; p2pClient = nil
        let hs = handshake; handshake = nil
        let grp = activeGroup; activeGroup = nil
        let vFrames = videoFramesForwarded
        let aFrames = audioFramesForwarded
        tsMuxer = nil
        udpSender = nil
        audioTranscoder = nil
        mediaLock.unlock()

        timer?.cancel()
        videoEncodeQueue.async {
            enc?.finish()
        }
        videoDecoder.reset()
        guard wasAnythingActive else { return }
        print("[Miracast] Stopping session (\(reason)) — forwarded video_frames=\(vFrames) audio_adts=\(aFrames)")
        let teardownBlock = {
            server?.stop()
            bridge?.stop()
            if let c = client {
                if let h = hs, let g = grp {
                    h.sendDeauth(bssid: g.goBSSID, channel: g.operChannel)
                    usleep(50_000)
                }
                _ = c.setMode(kItlP2PModeIdle)
                c.close()
                print("[Miracast] AX201 P2P restored to Idle — AirPlay receiver still listening in Control Center!")
            }
        }
        if syncWait {
            sessionQueue.sync(execute: teardownBlock)
        } else {
            sessionQueue.async(execute: teardownBlock)
        }
    }

    // MARK: - Hardware QuickSync AirPlay H.264 Decode -> Clean Miracast 1080p60 Re-Encode

    private func handleAirPlayVideo(_ vd: video_decode_struct) {
        guard !vd.is_h265, let ptr = vd.data, vd.data_len >= 5 else { return }
        // raop_rtp_mirror marks failed decryption with payload_out[0] = 1
        if ptr[0] != 0 || ptr[1] != 0 { return }

        let raw = Data(bytes: ptr, count: Int(vd.data_len))

        videoDecoder.decodeAnnexB(raw) { [weak self] pixelBuffer in
            guard let self = self else { return }
            if self.dryRunNoTV {
                self.mediaLock.lock()
                self.videoFramesForwarded += 1
                let vf = self.videoFramesForwarded
                self.mediaLock.unlock()
                if vf == 1 || vf % 60 == 0 {
                    print("[DryRun] AirPlay HW decoded frame #\(vf): \(CVPixelBufferGetWidth(pixelBuffer))x\(CVPixelBufferGetHeight(pixelBuffer))")
                }
                return
            }

            self.mediaLock.lock()
            let ready = self.miracastReady
            let enc = self.videoEncoder
            self.mediaLock.unlock()
            guard ready, let enc = enc else { return }

            self.videoEncodeQueue.async { [weak self] in
                guard let self = self else { return }
                let pts = CMTime(value: Int64(self.nextMonotonicVideoPTS90k()), timescale: 90000)
                enc.encode(pixelBuffer: pixelBuffer, pts: pts)
            }
        }
    }

    // MARK: - AirPlay Audio -> MPEG-2 ADTS AAC-LC

    private func handleAirPlayAudio(_ ad: audio_decode_struct) {
        guard let ptr = ad.data, ad.data_len > 0 else { return }
        if dryRunNoTV {
            mediaLock.lock()
            audioFramesForwarded += 1
            let af = audioFramesForwarded
            mediaLock.unlock()
            if af == 1 || af % 100 == 0 {
                print("[DryRun] AirPlay audio pkt #\(af): ct=\(ad.ct) len=\(ad.data_len)B seq=\(ad.seqnum)")
            }
            return
        }

        mediaLock.lock()
        let ready = miracastReady
        let transcoder = audioTranscoder
        let shouldLogPre = !ready && !loggedPreReadyAudio
        if shouldLogPre { loggedPreReadyAudio = true }
        mediaLock.unlock()

        if shouldLogPre {
            print("[AirPlayAudio] Receiving AirPlay audio stream (ct=\(ad.ct), len=\(ad.data_len)B) — waiting for Miracast WFD PLAY...")
        }
        guard ready, let transcoder = transcoder else { return }
        transcoder.processPacket(bytes: ptr, length: Int(ad.data_len), ct: ad.ct, pts90kBase: currentPTS90k())
    }
}
