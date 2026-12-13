// Copyright 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import Combine
import Data
import Foundation
import Web

@MainActor
public class ShieldsPanelViewModel: ObservableObject {
  private let tab: any TabState

  @Published public var stats: TrackingProtectionPageStats
  /// The requests blocked on the current page. Only used for debugging.
  ///
  /// Deliberately not `@Published`: blocked requests are appended on every
  /// blocked request, and only the debug view subscribes to them.
  public let blockedRequests: AnyPublisher<[BlockedRequestInfo], Never>
  @Published public var shieldsEnabled: Bool {
    didSet {
      guard !isUpdatingState else { return }
      tab.braveShieldsHelper?.setBraveShieldsEnabled(shieldsEnabled, for: tabURL)
      updateState()
    }
  }
  @Published public var blockAdsAndTrackingLevel: ShieldLevel {
    didSet {
      guard !isUpdatingState else { return }
      tab.braveShieldsHelper?.setShieldLevel(blockAdsAndTrackingLevel, for: tabURL)
    }
  }
  @Published public var blockScripts: Bool {
    didSet {
      guard !isUpdatingState else { return }
      tab.braveShieldsHelper?.setBlockScriptsEnabled(blockScripts, for: tabURL)
    }
  }
  @Published public var fingerprintProtection: Bool {
    didSet {
      guard !isUpdatingState else { return }
      tab.braveShieldsHelper?.setBlockFingerprintingEnabled(
        fingerprintProtection,
        for: tabURL
      )
    }
  }
  @Published public var sameDomainNavigationOnly: Bool {
    didSet {
      guard !isUpdatingState else { return }
      tab.braveShieldsHelper?.setSameDomainNavigationOnlyEnabled(
        sameDomainNavigationOnly,
        for: tabURL
      )
    }
  }
  @Published public var autoShredLevel: SiteShredLevel {
    didSet {
      guard !isUpdatingState else { return }
      tab.braveShieldsHelper?.setShredLevel(autoShredLevel, for: tabURL)
    }
  }
  /// Whether the element picker has blocked any elements on the current site
  @Published public var hasBlockedElements: Bool = false
  /// Whether we are clearing blocked elements and recompiling lists
  @Published public var isClearingBlockedElements: Bool = false
  /// Indicates if Advanced Controls are visible
  public let isAdvancedControlsEnabled: Bool
  /// Indicates if Shred is enabled
  public let isShredEnabled: Bool

  public var isPrivateBrowsing: Bool {
    tab.isPrivate
  }

  public var tabURL: URL? {
    tab.lastCommittedURL
  }

  /// If we are updating our state values, we don't want to assign to the domain preference.
  private var isUpdatingState: Bool = false

  public init(
    tab: some TabState,
    stats: some Publisher<TrackingProtectionPageStats, Never>,
    blockedRequests: AnyPublisher<[BlockedRequestInfo], Never>,
    isAdvancedControlsEnabled: Bool = true,
    isShredEnabled: Bool
  ) {
    self.tab = tab
    self.blockedRequests = blockedRequests
    self.shieldsEnabled =
      tab.braveShieldsHelper?.isBraveShieldsEnabled(for: tab.lastCommittedURL)
      ?? true
    // `considerAlwaysAggressiveETLDs` is `false` to mask that we may force
    // aggressive mode on some domains.
    self.blockAdsAndTrackingLevel =
      tab.braveShieldsHelper?.shieldLevel(
        for: tab.lastCommittedURL,
        considerAllShieldsOption: true,
        considerAlwaysAggressiveETLDs: false
      ) ?? .standard
    self.blockScripts =
      tab.braveShieldsHelper?.isShieldExpected(
        for: tab.lastCommittedURL,
        shield: .noScript,
        considerAllShieldsOption: true
      ) ?? false
    self.fingerprintProtection =
      tab.braveShieldsHelper?.isShieldExpected(
        for: tab.lastCommittedURL,
        shield: .fpProtection,
        considerAllShieldsOption: true
      ) ?? true
    self.sameDomainNavigationOnly =
      tab.braveShieldsHelper?.isSameDomainNavigationOnlyEnabled(
        for: tab.lastCommittedURL,
        considerAllShieldsOption: true
      ) ?? false
    self.autoShredLevel =
      tab.braveShieldsHelper?.shredLevel(
        for: tab.lastCommittedURL,
        considerAllShieldsOption: true
      ) ?? .never
    self.stats = .init()
    self.isAdvancedControlsEnabled = isAdvancedControlsEnabled
    self.isShredEnabled = isShredEnabled

    stats.receive(on: DispatchQueue.main).assign(to: &$stats)
  }

  /// Update our properties value without affecting the Domain's value.
  private func updateState() {
    isUpdatingState = true
    defer { isUpdatingState = false }
    shieldsEnabled = tab.braveShieldsHelper?.isBraveShieldsEnabled(for: tabURL) ?? true
    // `considerAlwaysAggressiveETLDs` is `false` to mask that we may force
    // aggressive mode on some domains.
    blockAdsAndTrackingLevel =
      tab.braveShieldsHelper?.shieldLevel(
        for: tabURL,
        considerAllShieldsOption: true,
        considerAlwaysAggressiveETLDs: false
      ) ?? .standard
    self.blockScripts =
      tab.braveShieldsHelper?.isShieldExpected(
        for: tabURL,
        shield: .noScript,
        considerAllShieldsOption: true
      ) ?? false
    self.fingerprintProtection =
      tab.braveShieldsHelper?.isShieldExpected(
        for: tabURL,
        shield: .fpProtection,
        considerAllShieldsOption: true
      ) ?? true
    self.sameDomainNavigationOnly =
      tab.braveShieldsHelper?.isSameDomainNavigationOnlyEnabled(
        for: tabURL,
        considerAllShieldsOption: true
      ) ?? false
    self.autoShredLevel =
      tab.braveShieldsHelper?.shredLevel(
        for: tabURL,
        considerAllShieldsOption: true
      ) ?? .never
  }
}
