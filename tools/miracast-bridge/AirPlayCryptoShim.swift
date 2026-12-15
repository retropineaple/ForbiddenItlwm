import Foundation
import CryptoKit

// C-callable CryptoKit implementations for UxPlay airplay_core (X25519, Ed25519, AES-128-GCM 16-byte IV).

@_cdecl("swift_x25519_generate")
public func swift_x25519_generate(_ privOut: UnsafeMutablePointer<UInt8>,
                                  _ pubOut: UnsafeMutablePointer<UInt8>) -> Int32 {
    let priv = Curve25519.KeyAgreement.PrivateKey()
    let privBytes = priv.rawRepresentation
    let pubBytes = priv.publicKey.rawRepresentation
    guard privBytes.count == 32, pubBytes.count == 32 else { return -1 }
    privBytes.copyBytes(to: privOut, count: 32)
    pubBytes.copyBytes(to: pubOut, count: 32)
    return 0
}

@_cdecl("swift_x25519_derive")
public func swift_x25519_derive(_ privIn: UnsafePointer<UInt8>,
                                _ peerPubIn: UnsafePointer<UInt8>,
                                _ secretOut: UnsafeMutablePointer<UInt8>) -> Int32 {
    do {
        let privData = Data(bytes: privIn, count: 32)
        let peerData = Data(bytes: peerPubIn, count: 32)
        let priv = try Curve25519.KeyAgreement.PrivateKey(rawRepresentation: privData)
        let peer = try Curve25519.KeyAgreement.PublicKey(rawRepresentation: peerData)
        let shared = try priv.sharedSecretFromKeyAgreement(with: peer)
        shared.withUnsafeBytes { raw in
            if let base = raw.baseAddress, raw.count >= 32 {
                memcpy(secretOut, base, 32)
            }
        }
        return 0
    } catch {
        return -1
    }
}

@_cdecl("swift_ed25519_from_seed")
public func swift_ed25519_from_seed(_ seedIn: UnsafePointer<UInt8>,
                                    _ pubOut: UnsafeMutablePointer<UInt8>) -> Int32 {
    do {
        let seedData = Data(bytes: seedIn, count: 32)
        let priv = try Curve25519.Signing.PrivateKey(rawRepresentation: seedData)
        let pub = priv.publicKey.rawRepresentation
        guard pub.count == 32 else { return -1 }
        pub.copyBytes(to: pubOut, count: 32)
        return 0
    } catch {
        return -1
    }
}

@_cdecl("swift_ed25519_sign")
public func swift_ed25519_sign(_ seedIn: UnsafePointer<UInt8>,
                               _ msgIn: UnsafePointer<UInt8>?,
                               _ msgLen: Int,
                               _ sigOut: UnsafeMutablePointer<UInt8>) -> Int32 {
    do {
        let seedData = Data(bytes: seedIn, count: 32)
        let priv = try Curve25519.Signing.PrivateKey(rawRepresentation: seedData)
        let msg = (msgIn != nil && msgLen > 0) ? Data(bytes: msgIn!, count: msgLen) : Data()
        let sig = try priv.signature(for: msg)
        guard sig.count == 64 else { return -1 }
        sig.copyBytes(to: sigOut, count: 64)
        return 0
    } catch {
        return -1
    }
}

@_cdecl("swift_ed25519_verify")
public func swift_ed25519_verify(_ pubIn: UnsafePointer<UInt8>,
                                 _ msgIn: UnsafePointer<UInt8>?,
                                 _ msgLen: Int,
                                 _ sigIn: UnsafePointer<UInt8>) -> Int32 {
    do {
        let pubData = Data(bytes: pubIn, count: 32)
        let pub = try Curve25519.Signing.PublicKey(rawRepresentation: pubData)
        let msg = (msgIn != nil && msgLen > 0) ? Data(bytes: msgIn!, count: msgLen) : Data()
        let sig = Data(bytes: sigIn, count: 64)
        return pub.isValidSignature(sig, for: msg) ? 1 : 0
    } catch {
        return 0
    }
}

@_cdecl("swift_aes128_gcm_encrypt")
public func swift_aes128_gcm_encrypt(_ keyIn: UnsafePointer<UInt8>,
                                     _ ivIn: UnsafePointer<UInt8>,
                                     _ ptIn: UnsafePointer<UInt8>?,
                                     _ ptLen: Int32,
                                     _ ctOut: UnsafeMutablePointer<UInt8>,
                                     _ tagOut: UnsafeMutablePointer<UInt8>) -> Int32 {
    do {
        let key = SymmetricKey(data: Data(bytes: keyIn, count: 16))
        let nonce = try AES.GCM.Nonce(data: Data(bytes: ivIn, count: 16))
        let pt = (ptIn != nil && ptLen > 0) ? Data(bytes: ptIn!, count: Int(ptLen)) : Data()
        let sealed = try AES.GCM.seal(pt, using: key, nonce: nonce)
        sealed.ciphertext.copyBytes(to: ctOut, count: sealed.ciphertext.count)
        sealed.tag.copyBytes(to: tagOut, count: 16)
        return Int32(sealed.ciphertext.count)
    } catch {
        return -1
    }
}

@_cdecl("swift_aes128_gcm_decrypt")
public func swift_aes128_gcm_decrypt(_ keyIn: UnsafePointer<UInt8>,
                                     _ ivIn: UnsafePointer<UInt8>,
                                     _ ctIn: UnsafePointer<UInt8>?,
                                     _ ctLen: Int32,
                                     _ tagIn: UnsafePointer<UInt8>,
                                     _ ptOut: UnsafeMutablePointer<UInt8>) -> Int32 {
    do {
        let key = SymmetricKey(data: Data(bytes: keyIn, count: 16))
        let nonce = try AES.GCM.Nonce(data: Data(bytes: ivIn, count: 16))
        let ct = (ctIn != nil && ctLen > 0) ? Data(bytes: ctIn!, count: Int(ctLen)) : Data()
        let tag = Data(bytes: tagIn, count: 16)
        let box = try AES.GCM.SealedBox(nonce: nonce, ciphertext: ct, tag: tag)
        let pt = try AES.GCM.open(box, using: key)
        pt.copyBytes(to: ptOut, count: pt.count)
        return Int32(pt.count)
    } catch {
        return -1
    }
}
