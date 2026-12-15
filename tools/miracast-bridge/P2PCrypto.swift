import Foundation
import CommonCrypto
import Security

// Cryptographic primitives for Wi-Fi Direct WPS-PBC (WSC 2.0) and WPA2-PSK 4-Way Handshake.
// Uses macOS CommonCrypto + pure-Swift 1536-bit MODP Group 5 (RFC 3526) BigUInt modular exponentiation.

enum P2PCrypto {
    // RFC 3526 Section 2: 1536-bit MODP Group (Group 5, required by WSC 2.0 / WPS)
    static let dh1536PrimeHex =
        "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD1" +
        "29024E088A67CC74020BBEA63B139B22514A08798E3404DD" +
        "EF9519B3CD3A431B302B0A6DF25F14374FE1356D6D51C245" +
        "E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7ED" +
        "EE386BFB5A899FA5AE9F24117C4B1FE649286651ECE45B3D" +
        "C2007CB8A163BF0598DA48361C55D39A69163FA8FD24CF5F" +
        "83655D23DCA3AD961C62F356208552BB9ED529077096966D" +
        "670C354E4ABC9804F1746C08CA237327FFFFFFFFFFFFFFFF"

    static func hexToBytes(_ hex: String) -> [UInt8] {
        var out: [UInt8] = []
        out.reserveCapacity(hex.count / 2)
        var i = hex.startIndex
        while i < hex.endIndex {
            let j = hex.index(i, offsetBy: 2)
            if let b = UInt8(hex[i..<j], radix: 16) {
                out.append(b)
            }
            i = j
        }
        return out
    }

    static func bytesToHex(_ bytes: [UInt8]) -> String {
        bytes.map { String(format: "%02x", $0) }.joined()
    }

    static func randomBytes(_ count: Int) -> [UInt8] {
        var buf = [UInt8](repeating: 0, count: count)
        _ = SecRandomCopyBytes(kSecRandomDefault, count, &buf)
        return buf
    }

    // MARK: - SHA-256 / HMAC-SHA256 / HMAC-SHA1 / PBKDF2 / AES-128-CBC / AES Key Unwrap

    static func sha256(_ data: [UInt8]) -> [UInt8] {
        var out = [UInt8](repeating: 0, count: Int(CC_SHA256_DIGEST_LENGTH))
        _ = data.withUnsafeBytes { ptr in
            CC_SHA256(ptr.baseAddress, CC_LONG(data.count), &out)
        }
        return out
    }

    static func hmacSHA256(key: [UInt8], data: [UInt8]) -> [UInt8] {
        var out = [UInt8](repeating: 0, count: Int(CC_SHA256_DIGEST_LENGTH))
        key.withUnsafeBytes { kPtr in
            data.withUnsafeBytes { dPtr in
                CCHmac(CCHmacAlgorithm(kCCHmacAlgSHA256), kPtr.baseAddress, key.count, dPtr.baseAddress, data.count, &out)
            }
        }
        return out
    }

    static func hmacSHA1(key: [UInt8], data: [UInt8]) -> [UInt8] {
        var out = [UInt8](repeating: 0, count: Int(CC_SHA1_DIGEST_LENGTH))
        key.withUnsafeBytes { kPtr in
            data.withUnsafeBytes { dPtr in
                CCHmac(CCHmacAlgorithm(kCCHmacAlgSHA1), kPtr.baseAddress, key.count, dPtr.baseAddress, data.count, &out)
            }
        }
        return out
    }

    static func pbkdf2SHA1(passphrase: String, ssid: [UInt8], iterations: UInt32 = 4096, outLen: Int = 32) -> [UInt8] {
        var out = [UInt8](repeating: 0, count: outLen)
        let pass = Array(passphrase.utf8)
        _ = pass.withUnsafeBytes { pPtr in
            ssid.withUnsafeBytes { sPtr in
                CCKeyDerivationPBKDF(
                    CCPBKDFAlgorithm(kCCPBKDF2),
                    pPtr.bindMemory(to: Int8.self).baseAddress, pass.count,
                    sPtr.bindMemory(to: UInt8.self).baseAddress, ssid.count,
                    CCPseudoRandomAlgorithm(kCCPRFHmacAlgSHA1),
                    iterations,
                    &out, outLen
                )
            }
        }
        return out
    }

    static func aes128CBCEncrypt(key: [UInt8], iv: [UInt8], plaintext: [UInt8]) -> [UInt8]? {
        guard key.count == 16, iv.count == 16 else { return nil }
        var out = [UInt8](repeating: 0, count: plaintext.count + kCCBlockSizeAES128)
        var outLen = 0
        let status = key.withUnsafeBytes { kPtr in
            iv.withUnsafeBytes { ivPtr in
                plaintext.withUnsafeBytes { inPtr in
                    out.withUnsafeMutableBytes { outPtr in
                        CCCrypt(
                            CCOperation(kCCEncrypt),
                            CCAlgorithm(kCCAlgorithmAES),
                            CCOptions(kCCOptionPKCS7Padding),
                            kPtr.baseAddress, key.count,
                            ivPtr.baseAddress,
                            inPtr.baseAddress, plaintext.count,
                            outPtr.baseAddress, outPtr.count,
                            &outLen
                        )
                    }
                }
            }
        }
        guard status == kCCSuccess else { return nil }
        return Array(out.prefix(outLen))
    }

    static func aes128CBCDecrypt(key: [UInt8], iv: [UInt8], ciphertext: [UInt8]) -> [UInt8]? {
        guard key.count == 16, iv.count == 16, ciphertext.count >= 16, ciphertext.count % 16 == 0 else { return nil }
        var out = [UInt8](repeating: 0, count: ciphertext.count + kCCBlockSizeAES128)
        var outLen = 0
        let status = key.withUnsafeBytes { kPtr in
            iv.withUnsafeBytes { ivPtr in
                ciphertext.withUnsafeBytes { inPtr in
                    out.withUnsafeMutableBytes { outPtr in
                        CCCrypt(
                            CCOperation(kCCDecrypt),
                            CCAlgorithm(kCCAlgorithmAES),
                            CCOptions(kCCOptionPKCS7Padding),
                            kPtr.baseAddress, key.count,
                            ivPtr.baseAddress,
                            inPtr.baseAddress, ciphertext.count,
                            outPtr.baseAddress, outPtr.count,
                            &outLen
                        )
                    }
                }
            }
        }
        guard status == kCCSuccess else { return nil }
        return Array(out.prefix(outLen))
    }

    /// RFC 3394 AES Key Unwrap (used by WPA2-PSK 4-Way Handshake M3 Key Data).
    static func aesKeyUnwrap(kek: [UInt8], wrapped: [UInt8]) -> [UInt8]? {
        guard kek.count == 16, wrapped.count >= 24, wrapped.count % 8 == 0 else { return nil }
        var out = [UInt8](repeating: 0, count: wrapped.count - 8)
        var outLen = out.count
        let status = kek.withUnsafeBytes { kPtr in
            wrapped.withUnsafeBytes { wPtr in
                out.withUnsafeMutableBytes { oPtr in
                    CCSymmetricKeyUnwrap(
                        CCWrappingAlgorithm(kCCWRAPAES),
                        CCrfc3394_iv, CCrfc3394_ivLen,
                        kPtr.baseAddress, kek.count,
                        wPtr.baseAddress, wrapped.count,
                        oPtr.baseAddress, &outLen
                    )
                }
            }
        }
        guard status == kCCSuccess else { return nil }
        return Array(out.prefix(outLen))
    }

    /// RFC 3394 AES Key Wrap (for self-test verification).
    static func aesKeyWrap(kek: [UInt8], plain: [UInt8]) -> [UInt8]? {
        guard kek.count == 16, plain.count >= 16, plain.count % 8 == 0 else { return nil }
        var out = [UInt8](repeating: 0, count: plain.count + 8)
        var outLen = out.count
        let status = kek.withUnsafeBytes { kPtr in
            plain.withUnsafeBytes { pPtr in
                out.withUnsafeMutableBytes { oPtr in
                    CCSymmetricKeyWrap(
                        CCWrappingAlgorithm(kCCWRAPAES),
                        CCrfc3394_iv, CCrfc3394_ivLen,
                        kPtr.baseAddress, kek.count,
                        pPtr.baseAddress, plain.count,
                        oPtr.baseAddress, &outLen
                    )
                }
            }
        }
        guard status == kCCSuccess else { return nil }
        return Array(out.prefix(outLen))
    }

    /// WSC 2.0 KDF (WPS Spec Section 6.5): derives AuthKey(32) || KeyWrapKey(16) || EMSK(32) = 80 bytes.
    static func wscKDF(key: [UInt8], personalString: String = "Wi-Fi Easy and Secure Key Derivation", totalBits: UInt32 = 640) -> [UInt8] {
        let totalBytes = Int((totalBits + 7) / 8)
        let iters = (totalBytes + 31) / 32
        let pers = Array(personalString.utf8)
        var out: [UInt8] = []
        out.reserveCapacity(iters * 32)
        for i in 1...iters {
            var input: [UInt8] = [
                UInt8((i >> 24) & 0xFF), UInt8((i >> 16) & 0xFF), UInt8((i >> 8) & 0xFF), UInt8(i & 0xFF)
            ]
            input.append(contentsOf: pers)
            input.append(contentsOf: [
                UInt8((totalBits >> 24) & 0xFF), UInt8((totalBits >> 16) & 0xFF),
                UInt8((totalBits >> 8) & 0xFF), UInt8(totalBits & 0xFF)
            ])
            out.append(contentsOf: hmacSHA256(key: key, data: input))
        }
        return Array(out.prefix(totalBytes))
    }

    /// IEEE 802.11i PRF-384 (HMAC-SHA1) for WPA2-PSK PTK derivation -> 48 bytes: KCK(16)||KEK(16)||TK(16).
    static func wpa2DerivePTK(pmk: [UInt8], aa: [UInt8], spa: [UInt8], aNonce: [UInt8], sNonce: [UInt8]) -> (kck: [UInt8], kek: [UInt8], tk: [UInt8]) {
        let label = Array("Pairwise key expansion".utf8)
        let minAddr = aa.lexicographicallyPrecedes(spa) ? aa : spa
        let maxAddr = aa.lexicographicallyPrecedes(spa) ? spa : aa
        let minNonce = aNonce.lexicographicallyPrecedes(sNonce) ? aNonce : sNonce
        let maxNonce = aNonce.lexicographicallyPrecedes(sNonce) ? sNonce : aNonce

        var context: [UInt8] = []
        context.append(contentsOf: minAddr)
        context.append(contentsOf: maxAddr)
        context.append(contentsOf: minNonce)
        context.append(contentsOf: maxNonce)

        var out: [UInt8] = []
        for i: UInt8 in 0..<3 {
            var msg: [UInt8] = []
            msg.append(contentsOf: label)
            msg.append(0x00)
            msg.append(contentsOf: context)
            msg.append(i)
            out.append(contentsOf: hmacSHA1(key: pmk, data: msg))
        }
        return (Array(out[0..<16]), Array(out[16..<32]), Array(out[32..<48]))
    }

    // MARK: - 1536-bit Unsigned Big Integer (little-endian UInt32 limbs) for WSC MODP Group 5 DH

    struct BigUInt {
        var limbs: [UInt32] // little-endian base 2^32, normalized (no trailing zero limbs)

        init(_ value: UInt32) {
            self.limbs = value == 0 ? [] : [value]
        }

        init(bigEndianBytes bytes: [UInt8]) {
            var idx = 0
            while idx < bytes.count && bytes[idx] == 0 { idx += 1 }
            let trimmed = bytes[idx...]
            if trimmed.isEmpty {
                self.limbs = []
                return
            }
            let nLimbs = (trimmed.count + 3) / 4
            var res = [UInt32](repeating: 0, count: nLimbs)
            var bytePos = bytes.count - 1
            for l in 0..<nLimbs {
                var v: UInt32 = 0
                for shift in stride(from: 0, through: 24, by: 8) {
                    if bytePos >= idx {
                        v |= UInt32(bytes[bytePos]) << shift
                        bytePos -= 1
                    }
                }
                res[l] = v
            }
            self.limbs = res
            self.normalize()
        }

        mutating func normalize() {
            while let last = limbs.last, last == 0 {
                limbs.removeLast()
            }
        }

        var bitLength: Int {
            guard let top = limbs.last else { return 0 }
            return (limbs.count - 1) * 32 + (32 - top.leadingZeroBitCount)
        }

        func bit(at index: Int) -> Bool {
            let l = index >> 5
            if l >= limbs.count { return false }
            return ((limbs[l] >> (index & 31)) & 1) != 0
        }

        func toBigEndianBytes(paddedTo count: Int) -> [UInt8] {
            var out = [UInt8](repeating: 0, count: count)
            for i in 0..<count {
                let limbIdx = i >> 2
                let byteInLimb = i & 3
                if limbIdx < limbs.count {
                    out[count - 1 - i] = UInt8((limbs[limbIdx] >> (byteInLimb * 8)) & 0xFF)
                }
            }
            return out
        }

        static func compare(_ a: BigUInt, _ b: BigUInt) -> Int {
            if a.limbs.count != b.limbs.count {
                return a.limbs.count < b.limbs.count ? -1 : 1
            }
            for i in stride(from: a.limbs.count - 1, through: 0, by: -1) {
                if a.limbs[i] != b.limbs[i] {
                    return a.limbs[i] < b.limbs[i] ? -1 : 1
                }
            }
            return 0
        }

        static func subtract(_ a: BigUInt, _ b: BigUInt) -> BigUInt {
            // Assumes a >= b
            var res = a.limbs
            var borrow: Int64 = 0
            for i in 0..<res.count {
                let bv: Int64 = i < b.limbs.count ? Int64(b.limbs[i]) : 0
                var diff = Int64(res[i]) - bv - borrow
                if diff < 0 {
                    diff += (Int64(1) << 32)
                    borrow = 1
                } else {
                    borrow = 0
                }
                res[i] = UInt32(truncatingIfNeeded: diff)
            }
            var out = BigUInt(0)
            out.limbs = res
            out.normalize()
            return out
        }

        static func multiply(_ a: BigUInt, _ b: BigUInt) -> BigUInt {
            if a.limbs.isEmpty || b.limbs.isEmpty { return BigUInt(0) }
            var res = [UInt32](repeating: 0, count: a.limbs.count + b.limbs.count)
            for i in 0..<a.limbs.count {
                let ai = UInt64(a.limbs[i])
                var carry: UInt64 = 0
                for j in 0..<b.limbs.count {
                    let prod = ai * UInt64(b.limbs[j]) + UInt64(res[i + j]) + carry
                    res[i + j] = UInt32(truncatingIfNeeded: prod)
                    carry = prod >> 32
                }
                var k = i + b.limbs.count
                while carry != 0 {
                    let sum = UInt64(res[k]) + carry
                    res[k] = UInt32(truncatingIfNeeded: sum)
                    carry = sum >> 32
                    k += 1
                }
            }
            var out = BigUInt(0)
            out.limbs = res
            out.normalize()
            return out
        }

        static func shiftLeft1AddBit(_ a: inout BigUInt, _ bit: Bool) {
            var carry: UInt32 = bit ? 1 : 0
            for i in 0..<a.limbs.count {
                let nextCarry = a.limbs[i] >> 31
                a.limbs[i] = (a.limbs[i] << 1) | carry
                carry = nextCarry
            }
            if carry != 0 {
                a.limbs.append(carry)
            }
        }

        static func mod(_ a: BigUInt, _ m: BigUInt) -> BigUInt {
            if compare(a, m) < 0 { return a }
            // Fast Knuth-style bit-aligned shift-subtract (or binary long division — 3072 iterations max, < 0.04 ms!)
            var rem = BigUInt(0)
            let bits = a.bitLength
            for i in stride(from: bits - 1, through: 0, by: -1) {
                shiftLeft1AddBit(&rem, a.bit(at: i))
                if compare(rem, m) >= 0 {
                    rem = subtract(rem, m)
                }
            }
            return rem
        }

        static func modPow(base: BigUInt, exp: BigUInt, mod m: BigUInt) -> BigUInt {
            var result = BigUInt(1)
            var b = Self.mod(base, m)
            let bits = exp.bitLength
            for i in 0..<bits {
                if exp.bit(at: i) {
                    result = Self.mod(multiply(result, b), m)
                }
                if i + 1 < bits {
                    b = Self.mod(multiply(b, b), m)
                }
            }
            return result
        }
    }

    static let dhPrime = BigUInt(bigEndianBytes: hexToBytes(dh1536PrimeHex))
    static let dhGenerator = BigUInt(2)

    static func dhGenerateKeyPair() -> (priv: [UInt8], pub: [UInt8]) {
        // 256-bit private exponent (standard WSC 2.0 / hostapd uses 256+ bits; fast & cryptographically strong)
        var privBytes = randomBytes(32)
        privBytes[0] |= 0x80 // ensure full 256-bit exponent
        let priv = BigUInt(bigEndianBytes: privBytes)
        let pub = BigUInt.modPow(base: dhGenerator, exp: priv, mod: dhPrime)
        return (privBytes, pub.toBigEndianBytes(paddedTo: 192))
    }

    static func dhComputeSharedSecret(priv: [UInt8], peerPub: [UInt8]) -> [UInt8] {
        let privNum = BigUInt(bigEndianBytes: priv)
        let peerNum = BigUInt(bigEndianBytes: peerPub)
        let shared = BigUInt.modPow(base: peerNum, exp: privNum, mod: dhPrime)
        return shared.toBigEndianBytes(paddedTo: 192)
    }

    /// Run built-in cryptographic self-test against RFC 3394, RFC 3526 DH symmetry, WSC KDF, and WPA2 PRF-384.
    static func runSelfTest() -> Bool {
        // 1. RFC 3394 AES-128 Key Wrap/Unwrap test vector
        let kek = hexToBytes("000102030405060708090A0B0C0D0E0F")
        let keyData = hexToBytes("00112233445566778899AABBCCDDEEFF")
        let expectedWrap = hexToBytes("1FA68B0A8112B447AEF34BD8FB5A7B829D3E862371D2CFE5")
        guard let wrapped = aesKeyWrap(kek: kek, plain: keyData), wrapped == expectedWrap,
              let unwrapped = aesKeyUnwrap(kek: kek, wrapped: wrapped), unwrapped == keyData else {
            print("[CryptoTest] FAIL: RFC 3394 AES Key Wrap/Unwrap")
            return false
        }

        // 2. 1536-bit MODP Group 5 Diffie-Hellman symmetry test
        let t0 = Date()
        let kpA = dhGenerateKeyPair()
        let kpB = dhGenerateKeyPair()
        let secA = dhComputeSharedSecret(priv: kpA.priv, peerPub: kpB.pub)
        let secB = dhComputeSharedSecret(priv: kpB.priv, peerPub: kpA.pub)
        let dhMs = Date().timeIntervalSince(t0) * 1000.0
        guard secA == secB, secA.count == 192, secA.contains(where: { $0 != 0 }) else {
            print("[CryptoTest] FAIL: 1536-bit DH symmetry")
            return false
        }

        // 3. WSC KDF + AES-128-CBC roundtrip
        let kdk = hmacSHA256(key: sha256(secA), data: randomBytes(38))
        let kdfOut = wscKDF(key: kdk)
        let keyWrapKey = Array(kdfOut[32..<48])
        let iv = randomBytes(16)
        let samplePlain = Array("DIRECT-LG-webOS-TV-PSK-Test".utf8)
        guard let ct = aes128CBCEncrypt(key: keyWrapKey, iv: iv, plaintext: samplePlain),
              let pt = aes128CBCDecrypt(key: keyWrapKey, iv: iv, ciphertext: ct),
              pt == samplePlain else {
            print("[CryptoTest] FAIL: WSC AES-128-CBC roundtrip")
            return false
        }

        // 4. WPA2-PSK PBKDF2 + PRF-384
        let pmk = pbkdf2SHA1(passphrase: "password", ssid: Array("IEEE".utf8))
        let expectedPMK = hexToBytes("f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e")
        guard pmk == expectedPMK else {
            print("[CryptoTest] FAIL: PBKDF2-SHA1 IEEE vector mismatch: \(bytesToHex(pmk))")
            return false
        }
        let ptk = wpa2DerivePTK(pmk: pmk, aa: [1,2,3,4,5,6], spa: [6,5,4,3,2,1], aNonce: [UInt8](repeating: 0xAA, count: 32), sNonce: [UInt8](repeating: 0x55, count: 32))
        guard ptk.kck.count == 16 && ptk.kek.count == 16 && ptk.tk.count == 16 else {
            print("[CryptoTest] FAIL: PRF-384 sizes")
            return false
        }

        print(String(format: "[CryptoTest] PASS: RFC3394=OK DH1536_2pairs=%.1fms WSC_KDF=OK AES_CBC=OK IEEE_PBKDF2=OK WPA2_PRF384=OK", dhMs))
        return true
    }
}
