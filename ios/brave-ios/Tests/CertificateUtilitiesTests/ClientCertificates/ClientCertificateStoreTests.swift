// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Foundation
import Preferences
import Security
import XCTest

@testable import CertificateUtilities

private final class InMemoryKeychain: ClientCertificateKeychain {
  var identities: [(identity: SecIdentity, label: String)] = []

  func add(_ identity: SecIdentity, label: String) throws(ClientCertificateImportError) {
    identities.append((identity, label))
  }

  func allIdentities() -> [SecIdentity] {
    identities.map(\.identity)
  }

  func delete(_ identity: SecIdentity) {
    identities.removeAll { CFEqual($0.identity, identity) }
  }
}

@MainActor
final class ClientCertificateStoreTests: XCTestCase {
  private var defaults: UserDefaults!
  private var keychain: InMemoryKeychain!
  private var siteChoices: Preferences.Option<[String: String]>!
  private var pkcs12Result: Result<[SecIdentity], ClientCertificateImportError> = .success([])

  override func setUp() {
    super.setUp()
    defaults = UserDefaults(suiteName: "ClientCertificateStoreTests")
    defaults.removePersistentDomain(forName: "ClientCertificateStoreTests")
    keychain = InMemoryKeychain()
    siteChoices = .init(key: "site-choices", default: [:], container: defaults)
  }

  override func tearDown() {
    defaults.removePersistentDomain(forName: "ClientCertificateStoreTests")
    super.tearDown()
  }

  private func makeStore() -> ClientCertificateStore {
    ClientCertificateStore(keychain: keychain, siteChoices: siteChoices) {
      [unowned self] _, _ throws(ClientCertificateImportError) in
      try pkcs12Result.get()
    }
  }

  private func space(_ host: String, port: Int = 443) -> URLProtectionSpace {
    URLProtectionSpace(
      host: host,
      port: port,
      protocol: NSURLProtectionSpaceHTTPS,
      realm: nil,
      authenticationMethod: NSURLAuthenticationMethodClientCertificate
    )
  }

  func testImportAddsCertificatesToKeychain() throws {
    pkcs12Result = .success([try makeIdentity("Alice")])
    let store = makeStore()

    let imported = try store.importPKCS12(Data([1]), password: "unused")

    XCTAssertEqual(imported.map(\.name), ["Alice"])
    XCTAssertEqual(store.certificates.map(\.name), ["Alice"])
    XCTAssertEqual(keychain.identities.map(\.label), ["Alice"])
  }

  func testCertificatesAreSortedByName() throws {
    pkcs12Result = .success([
      try makeIdentity("Zed"), try makeIdentity("alice"),
    ])
    let store = makeStore()
    try store.importPKCS12(Data([1]), password: "")
    XCTAssertEqual(store.certificates.map(\.name), ["alice", "Zed"])
  }

  func testImportingTheSameCertificateAgainFails() throws {
    pkcs12Result = .success([try makeIdentity("Alice")])
    let store = makeStore()
    try store.importPKCS12(Data([1]), password: "")

    XCTAssertThrowsError(try store.importPKCS12(Data([1]), password: "")) {
      XCTAssertEqual($0 as? ClientCertificateImportError, .alreadyImported)
    }
    XCTAssertEqual(keychain.identities.count, 1)
  }

  func testImportWithoutIdentityFails() {
    pkcs12Result = .success([])
    XCTAssertThrowsError(try makeStore().importPKCS12(Data([1]), password: "")) {
      XCTAssertEqual($0 as? ClientCertificateImportError, .noIdentity)
    }
  }

  func testImportErrorIsPassedThroughAndNothingIsStored() {
    pkcs12Result = .failure(.wrongPassword)
    XCTAssertThrowsError(try makeStore().importPKCS12(Data([1]), password: "wrong")) {
      XCTAssertEqual($0 as? ClientCertificateImportError, .wrongPassword)
    }
    XCTAssertTrue(keychain.identities.isEmpty)
  }

  func testRememberedChoiceIsPerHostAndPort() throws {
    pkcs12Result = .success([try makeIdentity("Alice")])
    let store = makeStore()
    let alice = try XCTUnwrap(try store.importPKCS12(Data([1]), password: "").first)

    store.remember(alice, for: space("Intranet.Example.com"))

    XCTAssertEqual(store.rememberedCertificate(for: space("intranet.example.com")), alice)
    XCTAssertNil(store.rememberedCertificate(for: space("intranet.example.com", port: 8443)))
    XCTAssertNil(store.rememberedCertificate(for: space("other.example.com")))
    XCTAssertEqual(store.rememberedSites(for: alice), ["intranet.example.com:443"])
  }

  func testRemoveDeletesCertificateAndForgetsItsSites() throws {
    pkcs12Result = .success([
      try makeIdentity("Alice"), try makeIdentity("Bob"),
    ])
    let store = makeStore()
    let imported = try store.importPKCS12(Data([1]), password: "")
    let alice = try XCTUnwrap(imported.first { $0.name == "Alice" })
    let bob = try XCTUnwrap(imported.first { $0.name == "Bob" })
    store.remember(alice, for: space("a.example.com"))
    store.remember(bob, for: space("b.example.com"))

    store.remove(alice)

    XCTAssertEqual(store.certificates, [bob])
    XCTAssertEqual(siteChoices.value, ["b.example.com:443": bob.id])
  }

  func testChoiceForMissingCertificateIsDropped() throws {
    pkcs12Result = .success([try makeIdentity("Alice")])
    let store = makeStore()
    let alice = try XCTUnwrap(try store.importPKCS12(Data([1]), password: "").first)
    store.remember(alice, for: space("a.example.com"))

    keychain.identities.removeAll()

    XCTAssertNil(store.rememberedCertificate(for: space("a.example.com")))
    XCTAssertTrue(siteChoices.value.isEmpty)
  }

  func testForgetSite() throws {
    pkcs12Result = .success([try makeIdentity("Alice")])
    let store = makeStore()
    let alice = try XCTUnwrap(try store.importPKCS12(Data([1]), password: "").first)
    store.remember(alice, for: space("a.example.com"))

    store.forgetSite("a.example.com:443")

    XCTAssertNil(store.rememberedCertificate(for: space("a.example.com")))
    XCTAssertEqual(store.certificates, [alice])
  }

  func testSystemPKCS12ImportRejectsInvalidData() {
    XCTAssertThrowsError(
      try ClientCertificateStore.systemPKCS12Import(Data("not a p12".utf8), password: "")
    ) {
      XCTAssertEqual($0 as? ClientCertificateImportError, .invalidFile)
    }
  }

  func testSystemPKCS12ImportReadsIdentity() throws {
    let password = UUID().uuidString
    let p12 = try TestIdentity.pkcs12(commonName: "PKCS12 Import", password: password)

    let identities = try ClientCertificateStore.systemPKCS12Import(p12, password: password)

    XCTAssertEqual(
      identities.compactMap(ClientCertificate.init(identity:)).map(\.name),
      ["PKCS12 Import"]
    )
  }

  func testSystemPKCS12ImportRejectsWrongPassword() throws {
    let p12 = try TestIdentity.pkcs12(commonName: "PKCS12 Import", password: UUID().uuidString)

    XCTAssertThrowsError(
      try ClientCertificateStore.systemPKCS12Import(p12, password: UUID().uuidString)
    ) {
      XCTAssertEqual($0 as? ClientCertificateImportError, .wrongPassword)
    }
  }
}

/// An in-memory identity from a throwaway PKCS#12 file, like the one the file picker hands over.
private func makeIdentity(_ commonName: String) throws -> SecIdentity {
  let password = UUID().uuidString
  let p12 = try TestIdentity.pkcs12(commonName: commonName, password: password)
  return try XCTUnwrap(try ClientCertificateStore.systemPKCS12Import(p12, password: password).first)
}
