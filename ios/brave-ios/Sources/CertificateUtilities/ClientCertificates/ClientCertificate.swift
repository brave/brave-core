// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import CryptoKit
import Foundation
import Security

/// A TLS client identity (certificate + private key) the user imported.
public struct ClientCertificate: Identifiable, Hashable, @unchecked Sendable {
  /// Hex SHA-256 of the DER certificate. Stable across launches, safe to persist.
  public let id: String
  /// The certificate's subject summary, e.g. its common name.
  public let name: String
  public let identity: SecIdentity

  public init?(identity: SecIdentity) {
    var certificate: SecCertificate?
    guard SecIdentityCopyCertificate(identity, &certificate) == errSecSuccess,
      let certificate
    else {
      return nil
    }
    self.identity = identity
    self.id = Self.fingerprint(of: certificate)
    self.name =
      (SecCertificateCopySubjectSummary(certificate) as String?) ?? String(id.prefix(16))
  }

  static func fingerprint(of certificate: SecCertificate) -> String {
    let der = SecCertificateCopyData(certificate) as Data
    return SHA256.hash(data: der).map { String(format: "%02x", $0) }.joined()
  }

  public static func == (lhs: Self, rhs: Self) -> Bool { lhs.id == rhs.id }
  public func hash(into hasher: inout Hasher) { hasher.combine(id) }
}

public enum ClientCertificateImportError: Error, Equatable {
  case wrongPassword
  case invalidFile
  case noIdentity
  case alreadyImported
  case keychain(OSStatus)
}
