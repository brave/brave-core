// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Foundation
import Security
import XCTest

@testable import CertificateUtilities

@MainActor
final class ClientCertificatePromptQueueTests: XCTestCase {
  private var date = Date(timeIntervalSince1970: 0)
  private var promptCount = 0

  private func makeQueue() -> ClientCertificatePromptQueue {
    ClientCertificatePromptQueue(declineInterval: 30) { [unowned self] in date }
  }

  private func prompt(
    returning choice: ClientCertificatePromptQueue.Choice
  ) -> @MainActor () async -> ClientCertificatePromptQueue.Choice {
    { [unowned self] in
      promptCount += 1
      return choice
    }
  }

  private func certificate() throws -> ClientCertificate {
    let password = UUID().uuidString
    let p12 = try TestIdentity.pkcs12(commonName: "Queue", password: password)
    let identity = try XCTUnwrap(
      try ClientCertificateStore.systemPKCS12Import(p12, password: password).first
    )
    return try XCTUnwrap(ClientCertificate(identity: identity))
  }

  func testDeclinedSiteIsNotAskedAgainUntilTheIntervalPasses() async {
    let queue = makeQueue()

    _ = await queue.choice(for: "a:443", prompt: prompt(returning: .noCertificate))
    date.addTimeInterval(29)
    let repeated = await queue.choice(for: "a:443", prompt: prompt(returning: .noCertificate))
    XCTAssertNil(repeated.certificate)
    XCTAssertEqual(promptCount, 1)

    date.addTimeInterval(2)
    _ = await queue.choice(for: "a:443", prompt: prompt(returning: .noCertificate))
    XCTAssertEqual(promptCount, 2)
  }

  func testDecliningOneSiteDoesNotSuppressOthers() async {
    let queue = makeQueue()
    _ = await queue.choice(for: "a:443", prompt: prompt(returning: .noCertificate))
    _ = await queue.choice(for: "b:443", prompt: prompt(returning: .noCertificate))
    XCTAssertEqual(promptCount, 2)
  }

  func testChoosingACertificateAsksAgainNextTime() async throws {
    let queue = makeQueue()
    let chosen = ClientCertificatePromptQueue.Choice(
      certificate: try certificate(),
      remember: false
    )

    _ = await queue.choice(for: "a:443", prompt: prompt(returning: chosen))
    _ = await queue.choice(for: "a:443", prompt: prompt(returning: chosen))

    // The server may reject the certificate, so the user must be able to pick another.
    XCTAssertEqual(promptCount, 2)
  }

  func testConcurrentRequestsForOneSiteShareOnePrompt() async throws {
    let queue = makeQueue()
    let chosen = try certificate()
    let (gate, release) = AsyncStream.makeStream(of: Void.self)
    let slowPrompt: @MainActor () async -> ClientCertificatePromptQueue.Choice = {
      [unowned self] in
      promptCount += 1
      for await _ in gate { break }
      return .init(certificate: chosen, remember: true)
    }

    async let first = queue.choice(for: "a:443", prompt: slowPrompt)
    async let second = queue.choice(for: "a:443", prompt: slowPrompt)
    await Task.yield()
    release.yield()
    let results = await [first, second]

    XCTAssertEqual(promptCount, 1)
    XCTAssertEqual(results.map(\.certificate), [chosen, chosen])
    XCTAssertEqual(results.map(\.remember), [true, true])
  }

  func testPromptsForDifferentSitesDoNotOverlap() async {
    let queue = makeQueue()
    var active = 0
    var maxActive = 0
    let trackedPrompt: @MainActor () async -> ClientCertificatePromptQueue.Choice = {
      active += 1
      maxActive = max(maxActive, active)
      await Task.yield()
      await Task.yield()
      active -= 1
      return .noCertificate
    }

    async let a = queue.choice(for: "a:443", prompt: trackedPrompt)
    async let b = queue.choice(for: "b:443", prompt: trackedPrompt)
    async let c = queue.choice(for: "c:443", prompt: trackedPrompt)
    _ = await [a, b, c]

    XCTAssertEqual(maxActive, 1)
  }
}
