import Foundation
import CoreVideo
import CoreMedia
import VideoToolbox
import AudioToolbox
import ScreenCaptureKit
import Darwin

// Hardware Intel QuickSync H.264 VideoToolbox encoder + ScreenCaptureKit display/audio capture
// feeding MPEGTSMuxer -> UDP RTP directly to LG 43LM6300PSB Miracast sink.

final class QuickSyncH264Encoder {
    private var session: VTCompressionSession?
    private let width: Int32
    private let height: Int32
    private let fps: Int32
    private let bitrate: Int32
    private var forceNextIDR = false
    private let lock = NSLock()

    let onEncodedFrame: (Data, UInt64, Bool) -> Void
    private(set) var encodedFrames: Int = 0
    private(set) var totalEncodeUs: Double = 0

    init(width: Int, height: Int, fps: Int, bitrateMbps: Int = 10, onEncodedFrame: @escaping (Data, UInt64, Bool) -> Void) throws {
        self.width = Int32(width)
        self.height = Int32(height)
        self.fps = Int32(fps)
        self.bitrate = Int32(bitrateMbps * 1_000_000)
        self.onEncodedFrame = onEncodedFrame

        let spec: [CFString: Any] = [
            kVTVideoEncoderSpecification_EnableHardwareAcceleratedVideoEncoder: true
        ]
        let srcAttrs: [CFString: Any] = [
            kCVPixelBufferPixelFormatTypeKey: kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
            kCVPixelBufferWidthKey: width,
            kCVPixelBufferHeightKey: height
        ]

        var s: VTCompressionSession?
        let status = VTCompressionSessionCreate(
            allocator: kCFAllocatorDefault,
            width: self.width,
            height: self.height,
            codecType: kCMVideoCodecType_H264,
            encoderSpecification: spec as CFDictionary,
            imageBufferAttributes: srcAttrs as CFDictionary,
            compressedDataAllocator: nil,
            outputCallback: nil,
            refcon: nil,
            compressionSessionOut: &s
        )
        guard status == noErr, let comp = s else {
            throw NSError(domain: "VideoToolbox", code: Int(status))
        }
        self.session = comp

        // Ultra-low-latency Miracast profile: real-time, zero B-frames, periodic IDR
        VTSessionSetProperty(comp, key: kVTCompressionPropertyKey_RealTime, value: kCFBooleanTrue)
        VTSessionSetProperty(comp, key: kVTCompressionPropertyKey_AllowFrameReordering, value: kCFBooleanFalse)
        VTSessionSetProperty(comp, key: kVTCompressionPropertyKey_ProfileLevel, value: kVTProfileLevel_H264_High_4_2)
        VTSessionSetProperty(comp, key: kVTCompressionPropertyKey_ExpectedFrameRate, value: NSNumber(value: fps))
        VTSessionSetProperty(comp, key: kVTCompressionPropertyKey_MaxKeyFrameInterval, value: NSNumber(value: fps))
        VTSessionSetProperty(comp, key: kVTCompressionPropertyKey_MaxKeyFrameIntervalDuration, value: NSNumber(value: 1.0))
        VTSessionSetProperty(comp, key: kVTCompressionPropertyKey_AverageBitRate, value: NSNumber(value: self.bitrate))
        let maxBytesPerSec = Int(Double(self.bitrate) / 8.0 * 1.35)
        VTSessionSetProperty(comp, key: kVTCompressionPropertyKey_DataRateLimits, value: [NSNumber(value: maxBytesPerSec), NSNumber(value: 1.0)] as CFArray)
        VTSessionSetProperty(comp, key: kVTCompressionPropertyKey_MaxFrameDelayCount, value: NSNumber(value: 0))

        let hwPtr = UnsafeMutablePointer<Unmanaged<CFTypeRef>?>.allocate(capacity: 1)
        hwPtr.initialize(to: nil)
        defer { hwPtr.deallocate() }
        if VTSessionCopyProperty(comp, key: kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder, allocator: kCFAllocatorDefault, valueOut: hwPtr) == noErr,
           let u = hwPtr.pointee {
            let val = u.takeRetainedValue()
            if CFGetTypeID(val) == CFBooleanGetTypeID() {
                let isHW = CFBooleanGetValue((val as! CFBoolean))
                print("[Encoder] VideoToolbox H.264 \(width)x\(height)@\(fps) \(bitrateMbps)Mbps hardware_quicksync=\(isHW)")
            }
        }

        VTCompressionSessionPrepareToEncodeFrames(comp)
    }

    func requestIDR() {
        lock.lock()
        forceNextIDR = true
        lock.unlock()
    }

    func encode(pixelBuffer: CVPixelBuffer, pts: CMTime) {
        guard let comp = session else { return }
        lock.lock()
        let forceIDR = forceNextIDR
        forceNextIDR = false
        lock.unlock()

        let props: CFDictionary? = forceIDR ? ([kVTEncodeFrameOptionKey_ForceKeyFrame: kCFBooleanTrue] as CFDictionary) : nil
        let t0 = DispatchTime.now().uptimeNanoseconds

        VTCompressionSessionEncodeFrame(comp, imageBuffer: pixelBuffer, presentationTimeStamp: pts, duration: CMTime(value: 1, timescale: fps), frameProperties: props, infoFlagsOut: nil) { [weak self] status, _, sampleBuffer in
            guard let self = self, status == noErr, let sb = sampleBuffer else { return }
            let elapsedUs = Double(DispatchTime.now().uptimeNanoseconds - t0) / 1000.0
            self.encodedFrames += 1
            self.totalEncodeUs += elapsedUs
            self.emitAnnexB(sampleBuffer: sb)
        }
    }

    func finish() {
        if let comp = session {
            VTCompressionSessionCompleteFrames(comp, untilPresentationTimeStamp: .invalid)
            VTCompressionSessionInvalidate(comp)
            session = nil
        }
    }

    private func emitAnnexB(sampleBuffer: CMSampleBuffer) {
        guard let dataBuf = CMSampleBufferGetDataBuffer(sampleBuffer) else { return }

        var isKeyframe = true
        if let attachments = CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, createIfNecessary: false) as? [[CFString: Any]],
           let first = attachments.first,
           let notSync = first[kCMSampleAttachmentKey_NotSync] as? Bool {
            isKeyframe = !notSync
        }

        var out = Data()
        // Annex-B Access Unit Delimiter (AUD) required by MPEG-TS H.264 / WFD R1
        out.append(contentsOf: [0x00, 0x00, 0x00, 0x01, 0x09, 0x10])

        if isKeyframe, let fmt = CMSampleBufferGetFormatDescription(sampleBuffer) {
            var paramCount = 0
            CMVideoFormatDescriptionGetH264ParameterSetAtIndex(fmt, parameterSetIndex: 0, parameterSetPointerOut: nil, parameterSetSizeOut: nil, parameterSetCountOut: &paramCount, nalUnitHeaderLengthOut: nil)
            for idx in 0..<paramCount {
                var ptr: UnsafePointer<UInt8>?
                var len = 0
                if CMVideoFormatDescriptionGetH264ParameterSetAtIndex(fmt, parameterSetIndex: idx, parameterSetPointerOut: &ptr, parameterSetSizeOut: &len, parameterSetCountOut: nil, nalUnitHeaderLengthOut: nil) == noErr,
                   let p = ptr, len > 0 {
                    out.append(contentsOf: [0x00, 0x00, 0x00, 0x01])
                    out.append(p, count: len)
                }
            }
        }

        var totalLen = 0
        var dataPtr: UnsafeMutablePointer<Int8>?
        guard CMBlockBufferGetDataPointer(dataBuf, atOffset: 0, lengthAtOffsetOut: nil, totalLengthOut: &totalLen, dataPointerOut: &dataPtr) == noErr,
              let base = dataPtr else { return }

        var offset = 0
        while offset + 4 <= totalLen {
            let b0 = UInt32(UInt8(bitPattern: base[offset]))
            let b1 = UInt32(UInt8(bitPattern: base[offset + 1]))
            let b2 = UInt32(UInt8(bitPattern: base[offset + 2]))
            let b3 = UInt32(UInt8(bitPattern: base[offset + 3]))
            let nalLen = Int((b0 << 24) | (b1 << 16) | (b2 << 8) | b3)
            offset += 4
            if nalLen <= 0 || offset + nalLen > totalLen { break }
            out.append(contentsOf: [0x00, 0x00, 0x00, 0x01])
            out.append(UnsafeRawPointer(base.advanced(by: offset)).assumingMemoryBound(to: UInt8.self), count: nalLen)
            offset += nalLen
        }

        let pts = CMSampleBufferGetPresentationTimeStamp(sampleBuffer)
        let pts90k = UInt64(max(0, CMTimeConvertScale(pts, timescale: 90000, method: .default).value))
        onEncodedFrame(out, pts90k, isKeyframe)
    }
}

final class UDPRTPSender {
    private let fd: Int32
    private var destAddr: sockaddr_in

    init(destIP: String, destPort: UInt16) throws {
        fd = socket(AF_INET, SOCK_DGRAM, 0)
        guard fd >= 0 else { throw NSError(domain: NSPOSIXErrorDomain, code: Int(errno)) }
        var sndBuf: Int32 = 2 * 1024 * 1024
        setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &sndBuf, socklen_t(MemoryLayout<Int32>.size))

        destAddr = sockaddr_in()
        destAddr.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
        destAddr.sin_family = sa_family_t(AF_INET)
        destAddr.sin_port = destPort.bigEndian
        inet_pton(AF_INET, destIP, &destAddr.sin_addr)
    }

    func send(_ data: Data) {
        data.withUnsafeBytes { ptr in
            withUnsafePointer(to: &destAddr) { addrPtr in
                addrPtr.withMemoryRebound(to: sockaddr.self, capacity: 1) { sa in
                    _ = sendto(fd, ptr.baseAddress, data.count, 0, sa, socklen_t(MemoryLayout<sockaddr_in>.size))
                }
            }
        }
    }

    deinit {
        close(fd)
    }
}

// Native macOS AudioToolbox 48 kHz stereo AAC-LC -> ISO/IEC 13818-7 ADTS encoder (128 kbps).
final class AACADTSAudioEncoder {
    private var converter: AudioConverterRef?
    private var pcmRing = [Int16]() // interleaved stereo Int16 @ 48 kHz (2048 Int16 = 1024 stereo frames = 21.33 ms)
    private let onADTSFrame: (Data, UInt64) -> Void
    private var encodedCount: Int = 0

    init(bitrate: UInt32 = 128_000, onADTSFrame: @escaping (Data, UInt64) -> Void) throws {
        self.onADTSFrame = onADTSFrame
        var inDesc = AudioStreamBasicDescription(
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
        var outDesc = AudioStreamBasicDescription(
            mSampleRate: 48000,
            mFormatID: kAudioFormatMPEG4AAC,
            mFormatFlags: UInt32(MPEG4ObjectID.AAC_LC.rawValue),
            mBytesPerPacket: 0,
            mFramesPerPacket: 1024,
            mBytesPerFrame: 0,
            mChannelsPerFrame: 2,
            mBitsPerChannel: 0,
            mReserved: 0
        )
        var conv: AudioConverterRef?
        let st = AudioConverterNew(&inDesc, &outDesc, &conv)
        guard st == noErr, let c = conv else {
            throw NSError(domain: "AudioToolbox", code: Int(st))
        }
        var br = bitrate
        AudioConverterSetProperty(c, kAudioConverterEncodeBitRate, UInt32(MemoryLayout<UInt32>.size), &br)
        self.converter = c
    }

    deinit {
        if let c = converter { AudioConverterDispose(c) }
    }

    func reset() {
        pcmRing.removeAll(keepingCapacity: true)
        if let c = converter { AudioConverterReset(c) }
    }

    func pushInterleavedInt16(_ samples: [Int16], pts90k: UInt64) {
        pcmRing.append(contentsOf: samples)
        let samplesPerAAC = 1024 * 2 // 1024 stereo frames = 2048 Int16 samples
        var frameIdx: UInt64 = 0
        while pcmRing.count >= samplesPerAAC {
            let chunk = Array(pcmRing.prefix(samplesPerAAC))
            pcmRing.removeFirst(samplesPerAAC)
            if let adts = encode1024Frames(chunk) {
                encodedCount += 1
                if encodedCount == 1 || encodedCount == 5 || encodedCount == 50 {
                    let head = adts.prefix(7).map { String(format: "%02x", $0) }.joined()
                    print("[Audio] AAC ADTS emitted #\(encodedCount): bytes=\(adts.count) hdr=\(head) pts90k=\(pts90k + frameIdx * 1920)")
                }
                // 1024 samples @ 48 kHz = 1920 ticks @ 90 kHz
                onADTSFrame(adts, pts90k + frameIdx * 1920)
            }
            frameIdx += 1
        }
    }

    private func encode1024Frames(_ pcm: [Int16]) -> Data? {
        guard let conv = converter else { return nil }
        var outBuf = [UInt8](repeating: 0, count: 2048)
        var outPktCount: UInt32 = 1
        var outPktDesc = AudioStreamPacketDescription()

        // Pin input PCM buffer in heap memory for the entire duration of AudioConverterFillComplexBuffer
        let byteCount = pcm.count * MemoryLayout<Int16>.size
        let pinnedPCM = UnsafeMutableRawPointer.allocate(byteCount: byteCount, alignment: 4)
        defer { pinnedPCM.deallocate() }
        pcm.withUnsafeBytes { src in
            if let base = src.baseAddress {
                pinnedPCM.copyMemory(from: base, byteCount: byteCount)
            }
        }

        final class InputBox {
            let ptr: UnsafeMutableRawPointer
            let byteCount: Int
            let frameCount: UInt32
            var consumed = false
            init(ptr: UnsafeMutableRawPointer, byteCount: Int, frameCount: UInt32) {
                self.ptr = ptr
                self.byteCount = byteCount
                self.frameCount = frameCount
            }
        }
        let box = InputBox(ptr: pinnedPCM, byteCount: byteCount, frameCount: UInt32(pcm.count / 2))
        let unmanaged = Unmanaged.passRetained(box)
        defer { unmanaged.release() }

        let proc: AudioConverterComplexInputDataProc = { _, ioNumberDataPackets, ioData, _, inUserData in
            guard let userData = inUserData else { return -50 }
            let b = Unmanaged<InputBox>.fromOpaque(userData).takeUnretainedValue()
            if b.consumed {
                ioNumberDataPackets.pointee = 0
                return noErr
            }
            b.consumed = true
            ioNumberDataPackets.pointee = b.frameCount
            ioData.pointee.mNumberBuffers = 1
            ioData.pointee.mBuffers.mNumberChannels = 2
            ioData.pointee.mBuffers.mDataByteSize = UInt32(b.byteCount)
            ioData.pointee.mBuffers.mData = b.ptr
            return noErr
        }

        let status: OSStatus = outBuf.withUnsafeMutableBytes { outPtr in
            var outList = AudioBufferList(
                mNumberBuffers: 1,
                mBuffers: AudioBuffer(
                    mNumberChannels: 2,
                    mDataByteSize: UInt32(outPtr.count),
                    mData: outPtr.baseAddress
                )
            )
            return AudioConverterFillComplexBuffer(
                conv,
                proc,
                unmanaged.toOpaque(),
                &outPktCount,
                &outList,
                &outPktDesc
            )
        }
        guard status == noErr, outPktCount == 1, outPktDesc.mDataByteSize > 0 else { return nil }

        let rawLen = Int(outPktDesc.mDataByteSize)
        let adtsLen = 7 + rawLen
        // ISO/IEC 13818-7 MPEG-2 ADTS header (ID=1 -> 0xF9, required by LG libpf-miracastplugin mpegversion=2!):
        // AAC-LC (profile=2 -> 1), 48 kHz (freqIdx=3), 2 ch (chCfg=2)
        var adts = Data(capacity: adtsLen)
        adts.append(0xFF)
        adts.append(0xF9)
        adts.append(0x4C) // (1<<6) | (3<<2) | 0
        adts.append(UInt8(0x80 | ((adtsLen >> 11) & 0x03)))
        adts.append(UInt8((adtsLen >> 3) & 0xFF))
        adts.append(UInt8(((adtsLen & 0x07) << 5) | 0x1F))
        adts.append(0xFC)
        adts.append(contentsOf: outBuf[0..<rawLen])
        return adts
    }
}

@available(macOS 13.0, *)
final class ScreenAudioStreamer: NSObject, SCStreamOutput {
    private var stream: SCStream?
    private let encoder: QuickSyncH264Encoder
    private let aacEncoder: AACADTSAudioEncoder?
    private let muxer: MPEGTSMuxer
    private let sender: UDPRTPSender
    private let useAAC: Bool
    private let audioQueue = DispatchQueue(label: "org.forbiddenitlwm.miracast.audio", qos: .userInteractive)
    private let videoQueue = DispatchQueue(label: "org.forbiddenitlwm.miracast.video", qos: .userInteractive)
    private var pcmAccum = Data()
    private var audioCallbacks = 0
    private var audioFramesSent = 0
    private var loggedFirstAudio = false

    init(session: WFDNegotiatedSession) throws {
        let sender = try UDPRTPSender(destIP: session.sinkIP, destPort: session.sinkRTPPort)
        self.sender = sender
        self.useAAC = !session.useLPCM
        let muxer = MPEGTSMuxer(useAAC: !session.useLPCM) { rtp in sender.send(rtp) }
        self.muxer = muxer
        if !session.useLPCM {
            self.aacEncoder = try AACADTSAudioEncoder(bitrate: 128_000) { adts, pts90k in
                muxer.writeAudioAAC(adts, pts90k: pts90k)
            }
        } else {
            self.aacEncoder = nil
        }
        // 8 Mbps 1080p60 fits comfortably inside HT MCS 5 P2P link with zero packet loss
        self.encoder = try QuickSyncH264Encoder(width: session.width, height: session.height, fps: session.fps, bitrateMbps: 8) { annexB, pts90k, key in
            muxer.writeVideoAccessUnit(annexB, pts90k: pts90k, isKeyframe: key)
        }
        super.init()
    }

    func requestIDR() { encoder.requestIDR() }

    func startLiveCapture(width: Int, height: Int, fps: Int) async throws {
        let content = try await SCShareableContent.excludingDesktopWindows(false, onScreenWindowsOnly: true)
        guard let display = content.displays.first else {
            throw NSError(domain: "ScreenCaptureKit", code: -1, userInfo: [NSLocalizedDescriptionKey: "No display available"])
        }
        let filter = SCContentFilter(display: display, excludingWindows: [])
        let cfg = SCStreamConfiguration()
        cfg.width = width
        cfg.height = height
        cfg.minimumFrameInterval = CMTime(value: 1, timescale: CMTimeScale(fps))
        cfg.pixelFormat = kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange
        cfg.queueDepth = 3
        cfg.capturesAudio = true
        cfg.excludesCurrentProcessAudio = true
        cfg.sampleRate = 48000
        cfg.channelCount = 2

        let sc = SCStream(filter: filter, configuration: cfg, delegate: nil)
        try sc.addStreamOutput(self, type: .screen, sampleHandlerQueue: videoQueue)
        try sc.addStreamOutput(self, type: .audio, sampleHandlerQueue: audioQueue)
        try await sc.startCapture()
        self.stream = sc
        print("[Capture] ScreenCaptureKit started (\(width)x\(height)@\(fps)fps + 48kHz stereo \(useAAC ? "AAC-LC ADTS 128kbps" : "LPCM"))")
    }

    func stop() {
        if let sc = stream {
            Task { try? await sc.stopCapture() }
            stream = nil
        }
        encoder.finish()
    }

    func stream(_ stream: SCStream, didOutputSampleBuffer sampleBuffer: CMSampleBuffer, of type: SCStreamOutputType) {
        if type == .screen {
            guard let pb = CMSampleBufferGetImageBuffer(sampleBuffer) else { return }
            let pts = CMSampleBufferGetPresentationTimeStamp(sampleBuffer)
            encoder.encode(pixelBuffer: pb, pts: pts)
        } else if type == .audio {
            handleAudioBuffer(sampleBuffer)
        }
    }

    private func handleAudioBuffer(_ sb: CMSampleBuffer) {
        guard CMSampleBufferIsValid(sb), CMSampleBufferDataIsReady(sb) else { return }
        let numFrames = CMSampleBufferGetNumSamples(sb)
        guard numFrames > 0 else { return }

        // Step 1: Query exact AudioBufferList size needed (avoids -12737 kCMSampleBufferError_ArrayTooSmall!)
        var sizeNeeded: Int = 0
        let qStatus = CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(
            sb,
            bufferListSizeNeededOut: &sizeNeeded,
            bufferListOut: nil,
            bufferListSize: 0,
            blockBufferAllocator: nil,
            blockBufferMemoryAllocator: nil,
            flags: 0,
            blockBufferOut: nil
        )
        guard (qStatus == noErr || qStatus == kCMSampleBufferError_ArrayTooSmall), sizeNeeded > 0 else {
            if !loggedFirstAudio {
                print("[Audio] WARNING: size query failed status=\(qStatus) sizeNeeded=\(sizeNeeded)")
                loggedFirstAudio = true
            }
            return
        }

        // Step 2: Allocate exact aligned buffer and extract AudioBufferList + retained CMBlockBuffer
        let allocSize = max(sizeNeeded, MemoryLayout<AudioBufferList>.size)
        let rawABL = UnsafeMutableRawPointer.allocate(byteCount: allocSize, alignment: 16)
        rawABL.initializeMemory(as: UInt8.self, repeating: 0, count: allocSize)
        defer { rawABL.deallocate() }
        let ablTyped = rawABL.assumingMemoryBound(to: AudioBufferList.self)

        var blockBuffer: CMBlockBuffer?
        let status = CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(
            sb,
            bufferListSizeNeededOut: nil,
            bufferListOut: ablTyped,
            bufferListSize: allocSize,
            blockBufferAllocator: kCFAllocatorDefault,
            blockBufferMemoryAllocator: kCFAllocatorDefault,
            flags: UInt32(kCMSampleBufferFlag_AudioBufferList_Assure16ByteAlignment),
            blockBufferOut: &blockBuffer
        )
        guard status == noErr else {
            if !loggedFirstAudio {
                print("[Audio] WARNING: CMSampleBufferGetAudioBufferList failed status=\(status) allocSize=\(allocSize)")
                loggedFirstAudio = true
            }
            return
        }
        let ablList = UnsafeMutableAudioBufferListPointer(ablTyped)
        guard ablList.count > 0 else { return }

        // Inspect format description to support Float32 planar/interleaved & Int16 cleanly
        var isFloat = true
        var isNonInterleaved = (ablList.count >= 2)
        var sampleRate: Double = 48000
        if let fmt = CMSampleBufferGetFormatDescription(sb),
           let asbd = CMAudioFormatDescriptionGetStreamBasicDescription(fmt)?.pointee {
            isFloat = (asbd.mFormatFlags & kAudioFormatFlagIsFloat) != 0
            isNonInterleaved = (asbd.mFormatFlags & kAudioFormatFlagIsNonInterleaved) != 0 || (ablList.count >= 2)
            sampleRate = asbd.mSampleRate
        }

        var interleaved = [Int16](repeating: 0, count: numFrames * 2)
        var energySum: Double = 0

        if isFloat {
            if isNonInterleaved && ablList.count >= 2,
               let lRaw = ablList[0].mData, let rRaw = ablList[1].mData {
                let lPtr = lRaw.assumingMemoryBound(to: Float.self)
                let rPtr = rRaw.assumingMemoryBound(to: Float.self)
                let lCount = Int(ablList[0].mDataByteSize) / MemoryLayout<Float>.size
                let rCount = Int(ablList[1].mDataByteSize) / MemoryLayout<Float>.size
                let n = min(numFrames, min(lCount, rCount))
                for i in 0..<n {
                    let lf = lPtr[i], rf = rPtr[i]
                    energySum += Double(lf * lf + rf * rf)
                    interleaved[i * 2]     = Int16(max(-32768.0, min(32767.0, lf * 32767.0)))
                    interleaved[i * 2 + 1] = Int16(max(-32768.0, min(32767.0, rf * 32767.0)))
                }
            } else if let raw = ablList[0].mData {
                let ptr = raw.assumingMemoryBound(to: Float.self)
                let ch = max(1, Int(ablList[0].mNumberChannels))
                let maxS = Int(ablList[0].mDataByteSize) / MemoryLayout<Float>.size
                for i in 0..<numFrames {
                    let li = min(i * ch, maxS - 1)
                    let ri = min(i * ch + (ch > 1 ? 1 : 0), maxS - 1)
                    let lf = ptr[li], rf = ptr[ri]
                    energySum += Double(lf * lf + rf * rf)
                    interleaved[i * 2]     = Int16(max(-32768.0, min(32767.0, lf * 32767.0)))
                    interleaved[i * 2 + 1] = Int16(max(-32768.0, min(32767.0, rf * 32767.0)))
                }
            }
        } else if let raw = ablList[0].mData {
            let ptr = raw.assumingMemoryBound(to: Int16.self)
            let n = min(numFrames * 2, Int(ablList[0].mDataByteSize) / MemoryLayout<Int16>.size)
            for i in 0..<n { interleaved[i] = ptr[i] }
        }

        audioCallbacks += 1
        let rms = sqrt(energySum / Double(max(1, numFrames * 2)))
        if !loggedFirstAudio || (audioCallbacks == 50) {
            print(String(format: "[Audio] cb#%d sr=%.0f sizeNeeded=%d buffers=%d frames=%d float=%d planar=%d rms=%.4f codec=%@",
                         audioCallbacks, sampleRate, sizeNeeded, ablList.count, numFrames, isFloat ? 1 : 0, isNonInterleaved ? 1 : 0, rms, useAAC ? "AAC-ADTS" : "LPCM"))
            loggedFirstAudio = true
        }

        let pts = CMSampleBufferGetPresentationTimeStamp(sb)
        let pts90k = UInt64(max(0, CMTimeConvertScale(pts, timescale: 90000, method: .default).value))

        if useAAC, let aac = aacEncoder {
            aac.pushInterleavedInt16(interleaved, pts90k: pts90k)
            audioFramesSent += 1
        } else {
            var beBytes = [UInt8](repeating: 0, count: interleaved.count * 2)
            for i in 0..<interleaved.count {
                let s = interleaved[i]
                beBytes[i * 2] = UInt8(truncatingIfNeeded: s >> 8)
                beBytes[i * 2 + 1] = UInt8(truncatingIfNeeded: s & 0xFF)
            }
            pcmAccum.append(contentsOf: beBytes)
            let chunkBytes = 3840
            while pcmAccum.count >= chunkBytes {
                let chunk = pcmAccum.prefix(chunkBytes)
                pcmAccum.removeFirst(chunkBytes)
                muxer.writeAudioLPCM(Data(chunk), pts90k: pts90k)
                audioFramesSent += 1
            }
        }
    }
}
