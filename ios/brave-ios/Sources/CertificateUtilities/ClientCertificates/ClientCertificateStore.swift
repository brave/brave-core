// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Foundation
import Preferences
import Security

extension Preferences {
  public struct ClientCertificates {
    /// Maps "host:port" to the `ClientCertificate.id` the user chose to always send there.
    /// Only written from normal (non-private) tabs.
    public static let siteChoices = Option<[String: String]>(
      key: "client-certificates.site-choices",
      default: [:]
    )
  }
}

/// Keychain access for client identities, abstracted so tests can use an in-memory copy.
public protocol ClientCertificateKeychain {
  func add(_ identity: SecIdentity, label: String) throws(ClientCertificateImportError)
  func allIdentities() -> [SecIdentity]
  func delete(_ identity: SecIdentity)
}

/// Stores identities in the app's Keychain, readable only on this device while it is unlocked, so
/// they are never synced to iCloud or restored to another device.
public struct SystemClientCertificateKeychain: ClientCertificateKeychain {
  public init() {}

  public func add(_ identity: SecIdentity, label: String) throws(ClientCertificateImportError) {
    let attributes: [CFString: Any] = [
      kSecValueRef: identity,
      kSecAttrLabel: label,
      kSecAttrAccessible: kSecAttrAccessibleWhenUnlockedThisDeviceOnly,
    ]
    let status = SecItemAdd(attributes as CFDictionary, nil)
    switch status {
    case errSecSuccess: return
    case errSecDuplicateItem: throw .alreadyImported
    default: throw .keychain(status)
    }
  }

  public func allIdentities() -> [SecIdentity] {
    let query: [CFString: Any] = [
      kSecClass: kSecClassIdentity,
      kSecReturnRef: true,
      kSecMatchLimit: kSecMatchLimitAll,
    ]
    var result: CFTypeRef?
    guard SecItemCopyMatching(query as CFDictionary, &result) == errSecSuccess,
      let items = result as? [Any]
    else {
      return []
    }
    // Force casting is the documented way to bridge CF types returned by the Keychain.
    return items.map { $0 as! SecIdentity }
  }

  public func delete(_ identity: SecIdentity) {
    var certificate: SecCertificate?
    if SecIdentityCopyCertificate(identity, &certificate) == errSecSuccess, let certificate {
      SecItemDelete([kSecClass: kSecClassCertificate, kSecValueRef: certificate] as CFDictionary)
    }
    var key: SecKey?
    if SecIdentityCopyPrivateKey(identity, &key) == errSecSuccess, let key {
      SecItemDelete([kSecClass: kSecClassKey, kSecValueRef: key] as CFDictionary)
    }
  }
}

/// The user's imported client certificates and the sites they chose to always send one to.
@MainActor
public final class ClientCertificateStore {
  public typealias PKCS12Importer = (Data, String) throws(ClientCertificateImportError) ->
    [SecIdentity]

  private let keychain: any ClientCertificateKeychain
  private let siteChoices: Preferences.Option<[String: String]>
  private let pkcs12Import: PKCS12Importer

  public init(
    keychain: any ClientCertificateKeychain,
    siteChoices: Preferences.Option<[String: String]>,
    pkcs12Import: @escaping PKCS12Importer
  ) {
    self.keychain = keychain
    self.siteChoices = siteChoices
    self.pkcs12Import = pkcs12Import
  }

  public convenience init() {
    self.init(
      keychain: SystemClientCertificateKeychain(),
      siteChoices: Preferences.ClientCertificates.siteChoices,
      pkcs12Import: Self.systemPKCS12Import
    )
  }

  public var certificates: [ClientCertificate] {
    keychain.allIdentities()
      .compactMap(ClientCertificate.init(identity:))
      .sorted { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
  }

  /// Imports every identity in a PKCS#12 (.p12/.pfx) file. The password is only used to decrypt the
  /// file and is never stored.
  @discardableResult
  public func importPKCS12(
    _ data: Data,
    password: String
  ) throws(ClientCertificateImportError) -> [ClientCertificate] {
    let imported = try pkcs12Import(data, password).compactMap(ClientCertificate.init(identity:))
    guard !imported.isEmpty else { throw .noIdentity }
    let existing = Set(certificates.map(\.id))
    if imported.allSatisfy({ existing.contains($0.id) }) {
      throw .alreadyImported
    }
    for certificate in imported where !existing.contains(certificate.id) {
      try keychain.add(certificate.identity, label: certificate.name)
    }
    return imported
  }

  /// Deletes the certificate and its private key, and forgets every site it was remembered for.
  public func remove(_ certificate: ClientCertificate) {
    keychain.delete(certificate.identity)
    siteChoices.value = siteChoices.value.filter { $0.value != certificate.id }
  }

  public func rememberedCertificate(for protectionSpace: URLProtectionSpace) -> ClientCertificate? {
    let key = Self.siteKey(for: protectionSpace)
    guard let id = siteChoices.value[key] else { return nil }
    guard let certificate = certificates.first(where: { $0.id == id }) else {
      // The certificate was removed outside of `remove(_:)`, drop the stale choice.
      siteChoices.value[key] = nil
      return nil
    }
    return certificate
  }

  public func remember(_ certificate: ClientCertificate, for protectionSpace: URLProtectionSpace) {
    siteChoices.value[Self.siteKey(for: protectionSpace)] = certificate.id
  }

  /// The "host:port" sites `certificate` is always sent to.
  public func rememberedSites(for certificate: ClientCertificate) -> [String] {
    siteChoices.value.filter { $0.value == certificate.id }.map(\.key).sorted()
  }

  public func forgetSite(_ site: String) {
    siteChoices.value[site] = nil
  }

  /// The "host:port" a choice for `protectionSpace` is stored under.
  public static func siteKey(for protectionSpace: URLProtectionSpace) -> String {
    "\(protectionSpace.host.lowercased()):\(protectionSpace.port)"
  }

  nonisolated public static func systemPKCS12Import(
    _ data: Data,
    password: String
  ) throws(ClientCertificateImportError) -> [SecIdentity] {
    var items: CFArray?
    let status = SecPKCS12Import(
      data as CFData,
      [kSecImportExportPassphrase: password] as CFDictionary,
      &items
    )
    switch status {
    case errSecSuccess: break
    case errSecAuthFailed, errSecPkcs12VerifyFailure: throw .wrongPassword
    case errSecDecode, errSecUnknownFormat: throw .invalidFile
    default: throw .keychain(status)
    }
    let entries = (items as? [[String: Any]]) ?? []
    return entries.compactMap { entry in
      guard let identity = entry[kSecImportItemIdentity as String] else { return nil }
      return (identity as! SecIdentity)
    }
  }
}
