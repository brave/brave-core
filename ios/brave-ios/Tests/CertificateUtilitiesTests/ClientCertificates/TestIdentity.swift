// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import CommonCrypto
import CryptoKit
import Foundation
import Security

/// Builds throwaway self-signed P-256 identities as password-protected PKCS#12 files at test time,
/// so no certificates or private keys need to be checked in and no Keychain access is needed.
enum TestIdentity {
  enum Failure: Error {
    case keyGeneration
    case signing
    case encryption
  }

  /// A PKCS#12 file like OpenSSL 3 writes by default: the key is encrypted with PBES2
  /// (PBKDF2-HMAC-SHA256, AES-256-CBC) and the file is integrity-protected with HMAC-SHA256.
  static func pkcs12(commonName: String, password: String) throws -> Data {
    guard
      let privateKey = SecKeyCreateRandomKey(
        [kSecAttrKeyType: kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeySizeInBits: 256]
          as CFDictionary,
        nil
      ),
      let publicKey = SecKeyCopyPublicKey(privateKey),
      let publicKeyData = SecKeyCopyExternalRepresentation(publicKey, nil) as Data?,
      let privateKeyData = SecKeyCopyExternalRepresentation(privateKey, nil) as Data?
    else {
      throw Failure.keyGeneration
    }
    let publicPoint = [UInt8](publicKeyData)
    // The private external representation is 04 || X || Y || D.
    let scalar = [UInt8](privateKeyData.suffix(32))

    let certificate = try selfSignedCertificate(
      commonName: commonName,
      publicPoint: publicPoint,
      privateKey: privateKey
    )
    let localKeyID = [UInt8](SHA256.hash(data: Data(publicPoint)).prefix(20))
    let attributes = DER.tlv(
      0x31,
      DER.sequence(
        DER.oid([0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x09, 0x15]),  // localKeyID
        DER.tlv(0x31, DER.octetString(localKeyID))
      )
    )

    let certBag = DER.sequence(
      DER.oid([0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x0C, 0x0A, 0x01, 0x03]),  // certBag
      DER.explicit(
        0,
        DER.sequence(
          DER.oid([0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x09, 0x16, 0x01]),  // x509Certificate
          DER.explicit(0, DER.octetString(certificate))
        )
      ),
      attributes
    )
    let keyBag = DER.sequence(
      // pkcs8ShroudedKeyBag
      DER.oid([0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x0C, 0x0A, 0x01, 0x02]),
      DER.explicit(
        0,
        try encryptedPrivateKeyInfo(
          privateKeyInfo(scalar: scalar, publicPoint: publicPoint),
          password: password
        )
      ),
      attributes
    )

    let authenticatedSafe = DER.sequence(dataContentInfo(DER.sequence(certBag, keyBag)))
    return Data(
      DER.sequence(
        DER.integer(3),
        dataContentInfo(authenticatedSafe),
        macData(over: authenticatedSafe, password: password)
      )
    )
  }

  // MARK: - X.509

  private static let ecdsaWithSHA256 = DER.sequence(
    DER.oid([0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x04, 0x03, 0x02])
  )
  private static let ecP256Algorithm = DER.sequence(
    DER.oid([0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x02, 0x01]),  // id-ecPublicKey
    DER.oid([0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x03, 0x01, 0x07])  // prime256v1
  )

  private static func selfSignedCertificate(
    commonName: String,
    publicPoint: [UInt8],
    privateKey: SecKey
  ) throws -> [UInt8] {
    let name = DER.sequence(
      DER.tlv(
        0x31,
        DER.sequence(
          DER.oid([0x55, 0x04, 0x03]),  // commonName
          DER.tlv(0x0C, Array(commonName.utf8))
        )
      )
    )
    let now = Date()
    var serial = (0..<8).map { _ in UInt8.random(in: 0...255) }
    serial[0] &= 0x7F  // Keep the serial positive.
    let tbs = DER.sequence(
      DER.explicit(0, DER.integer(2)),  // v3
      DER.tlv(0x02, serial),
      ecdsaWithSHA256,
      name,
      DER.sequence(
        DER.utcTime(now.addingTimeInterval(-3600)),
        DER.utcTime(now.addingTimeInterval(86400))
      ),
      name,
      DER.sequence(ecP256Algorithm, DER.bitString(publicPoint))
    )
    guard
      let signature = SecKeyCreateSignature(
        privateKey,
        .ecdsaSignatureMessageX962SHA256,
        Data(tbs) as CFData,
        nil
      ) as Data?
    else {
      throw Failure.signing
    }
    return DER.sequence(tbs, ecdsaWithSHA256, DER.bitString([UInt8](signature)))
  }

  // MARK: - PKCS#8

  private static func privateKeyInfo(scalar: [UInt8], publicPoint: [UInt8]) -> [UInt8] {
    let ecPrivateKey = DER.sequence(
      DER.integer(1),
      DER.octetString(scalar),
      DER.explicit(1, DER.bitString(publicPoint))
    )
    return DER.sequence(DER.integer(0), ecP256Algorithm, DER.octetString(ecPrivateKey))
  }

  private static func encryptedPrivateKeyInfo(
    _ plaintext: [UInt8],
    password: String
  ) throws -> [UInt8] {
    let salt = randomBytes(16)
    let iv = randomBytes(16)
    let iterations = 2048
    var key = [UInt8](repeating: 0, count: 32)
    let passwordBytes = Array(password.utf8)
    guard
      CCKeyDerivationPBKDF(
        CCPBKDFAlgorithm(kCCPBKDF2),
        password,
        passwordBytes.count,
        salt,
        salt.count,
        CCPseudoRandomAlgorithm(kCCPRFHmacAlgSHA256),
        UInt32(iterations),
        &key,
        key.count
      ) == kCCSuccess
    else {
      throw Failure.encryption
    }
    var ciphertext = [UInt8](repeating: 0, count: plaintext.count + kCCBlockSizeAES128)
    var ciphertextLength = 0
    guard
      CCCrypt(
        CCOperation(kCCEncrypt),
        CCAlgorithm(kCCAlgorithmAES),
        CCOptions(kCCOptionPKCS7Padding),
        key,
        key.count,
        iv,
        plaintext,
        plaintext.count,
        &ciphertext,
        ciphertext.count,
        &ciphertextLength
      ) == kCCSuccess
    else {
      throw Failure.encryption
    }

    let hmacWithSHA256 = DER.sequence(
      DER.oid([0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x02, 0x09]),
      DER.tlv(0x05, [])
    )
    let pbes2 = DER.sequence(
      DER.oid([0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x05, 0x0D]),
      DER.sequence(
        DER.sequence(
          DER.oid([0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x05, 0x0C]),  // PBKDF2
          DER.sequence(DER.octetString(salt), DER.integer(iterations), hmacWithSHA256)
        ),
        DER.sequence(
          DER.oid([0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x01, 0x2A]),  // aes256-CBC
          DER.octetString(iv)
        )
      )
    )
    return DER.sequence(pbes2, DER.octetString(Array(ciphertext.prefix(ciphertextLength))))
  }

  // MARK: - PKCS#12

  private static func dataContentInfo(_ content: [UInt8]) -> [UInt8] {
    DER.sequence(
      DER.oid([0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x07, 0x01]),  // data
      DER.explicit(0, DER.octetString(content))
    )
  }

  private static func macData(over content: [UInt8], password: String) -> [UInt8] {
    let salt = randomBytes(16)
    let iterations = 2048
    let key = pkcs12MACKey(password: password, salt: salt, iterations: iterations)
    let mac = HMAC<SHA256>.authenticationCode(for: content, using: SymmetricKey(data: key))
    return DER.sequence(
      DER.sequence(
        DER.sequence(
          DER.oid([0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01]),  // sha256
          DER.tlv(0x05, [])
        ),
        DER.octetString(Array(mac))
      ),
      DER.octetString(salt),
      DER.integer(iterations)
    )
  }

  /// RFC 7292 appendix B.2 key derivation with SHA-256 for the MAC key (ID 3). The 32 byte key is
  /// exactly one SHA-256 output, so only the first round is needed.
  private static func pkcs12MACKey(password: String, salt: [UInt8], iterations: Int) -> [UInt8] {
    let v = 64
    func fill(_ bytes: [UInt8]) -> [UInt8] {
      guard !bytes.isEmpty else { return [] }
      let length = v * ((bytes.count + v - 1) / v)
      return (0..<length).map { bytes[$0 % bytes.count] }
    }
    // BMPString (UTF-16BE) with a two byte null terminator.
    let passwordBytes: [UInt8] =
      password.utf16.flatMap { unit -> [UInt8] in [UInt8(unit >> 8), UInt8(unit & 0xFF)] }
      + [0, 0]
    let i = fill(salt) + fill(passwordBytes)
    let d = [UInt8](repeating: 3, count: v)

    var a = [UInt8](SHA256.hash(data: d + i))
    for _ in 1..<iterations {
      a = [UInt8](SHA256.hash(data: a))
    }
    return a
  }

  private static func randomBytes(_ count: Int) -> [UInt8] {
    (0..<count).map { _ in UInt8.random(in: 0...255) }
  }
}

/// The few DER encodings needed to build minimal X.509 and PKCS#12 structures.
private enum DER {
  static func tlv(_ tag: UInt8, _ content: [UInt8]) -> [UInt8] {
    [tag] + length(content.count) + content
  }

  static func sequence(_ items: [UInt8]...) -> [UInt8] {
    tlv(0x30, items.flatMap { $0 })
  }

  static func explicit(_ number: UInt8, _ content: [UInt8]) -> [UInt8] {
    tlv(0xA0 | number, content)
  }

  static func oid(_ encoded: [UInt8]) -> [UInt8] {
    tlv(0x06, encoded)
  }

  static func octetString(_ bytes: [UInt8]) -> [UInt8] {
    tlv(0x04, bytes)
  }

  static func bitString(_ bytes: [UInt8]) -> [UInt8] {
    tlv(0x03, [0x00] + bytes)
  }

  static func integer(_ value: Int) -> [UInt8] {
    var bytes: [UInt8] = []
    var remaining = value
    repeat {
      bytes.insert(UInt8(remaining & 0xFF), at: 0)
      remaining >>= 8
    } while remaining > 0
    if bytes[0] & 0x80 != 0 {
      bytes.insert(0, at: 0)
    }
    return tlv(0x02, bytes)
  }

  static func utcTime(_ date: Date) -> [UInt8] {
    let formatter = DateFormatter()
    formatter.locale = Locale(identifier: "en_US_POSIX")
    formatter.timeZone = TimeZone(identifier: "UTC")
    formatter.dateFormat = "yyMMddHHmmss'Z'"
    return tlv(0x17, Array(formatter.string(from: date).utf8))
  }

  private static func length(_ count: Int) -> [UInt8] {
    guard count >= 0x80 else { return [UInt8(count)] }
    var bytes: [UInt8] = []
    var remaining = count
    while remaining > 0 {
      bytes.insert(UInt8(remaining & 0xFF), at: 0)
      remaining >>= 8
    }
    return [0x80 | UInt8(bytes.count)] + bytes
  }
}
