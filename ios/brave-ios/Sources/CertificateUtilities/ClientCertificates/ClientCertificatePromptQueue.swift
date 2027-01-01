// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Foundation

/// Shows one client certificate prompt at a time and answers repeated challenges without asking.
///
/// WebKit re-issues a challenge several times after the user declines, and a page's subresources
/// can challenge concurrently, so without this the user would see a burst of identical prompts.
@MainActor
public final class ClientCertificatePromptQueue {
  public struct Choice: Sendable {
    public let certificate: ClientCertificate?
    public let remember: Bool

    public init(certificate: ClientCertificate?, remember: Bool) {
      self.certificate = certificate
      self.remember = remember
    }

    public static let noCertificate = Choice(certificate: nil, remember: false)
  }

  private let declineInterval: TimeInterval
  private let now: () -> Date
  private var inFlight: [String: Task<Choice, Never>] = [:]
  private var lastPrompt: Task<Void, Never>?
  private var declinedAt: [String: Date] = [:]

  /// - Parameter declineInterval: How long a site isn't asked again after the user declines it.
  public init(declineInterval: TimeInterval = 30, now: @escaping () -> Date = Date.init) {
    self.declineInterval = declineInterval
    self.now = now
  }

  /// Returns the user's choice for `site`, running `prompt` only when needed. Concurrent calls for
  /// the same site share one prompt, and prompts for different sites run one after another.
  public func choice(
    for site: String,
    prompt: @escaping @MainActor () async -> Choice
  ) async -> Choice {
    if let declined = declinedAt[site], now().timeIntervalSince(declined) < declineInterval {
      return .noCertificate
    }
    if let pending = inFlight[site] {
      return await pending.value
    }
    let previous = lastPrompt
    let task = Task { @MainActor in
      await previous?.value
      return await prompt()
    }
    inFlight[site] = task
    lastPrompt = Task { _ = await task.value }

    let choice = await task.value
    inFlight[site] = nil
    declinedAt[site] = choice.certificate == nil ? now() : nil
    return choice
  }
}
