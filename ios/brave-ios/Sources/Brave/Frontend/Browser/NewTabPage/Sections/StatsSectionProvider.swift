// Copyright 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShields
import BraveStrings
import BraveUI
import Foundation
import Preferences
import Shared
import SwiftUI
import UIKit

class StatsSectionProvider: NSObject, NTPSectionProvider {
  private let isPrivateBrowsing: Bool
  private let prefs: any PrefService
  private let shieldStats: BraveGlobalShieldStats
  var openPrivacyHubPressed: () -> Void
  var hidePrivacyHubPressed: () -> Void
  var openBraveRecapPressed: () -> Void

  init(
    isPrivateBrowsing: Bool,
    prefs: any PrefService,
    shieldStats: BraveGlobalShieldStats,
    openPrivacyHubPressed: @escaping () -> Void,
    hidePrivacyHubPressed: @escaping () -> Void,
    openBraveRecapPressed: @escaping () -> Void
  ) {
    self.isPrivateBrowsing = isPrivateBrowsing
    self.prefs = prefs
    self.shieldStats = shieldStats
    self.openPrivacyHubPressed = openPrivacyHubPressed
    self.hidePrivacyHubPressed = hidePrivacyHubPressed
    self.openBraveRecapPressed = openBraveRecapPressed
  }

  private var showsRecapBanner: Bool {
    FeatureList.kBraveRecap.enabled && !isPrivateBrowsing
      && prefs.integer(forPath: kNewTabPageRecapPromoDismissedVersionPrefName)
        < kCurrentRecapPromoVersion
      && shieldStats.adsAndTrackersBlocked >= kMinBlockedForRecapPromo
  }

  private func dismissRecapBanner() {
    prefs.set(kCurrentRecapPromoVersion, forPath: kNewTabPageRecapPromoDismissedVersionPrefName)
  }

  func collectionView(
    _ collectionView: UICollectionView,
    numberOfItemsInSection section: Int
  ) -> Int {
    return showsRecapBanner || Preferences.NewTabPage.showNewTabPrivacyHub.value ? 1 : 0
  }

  func registerCells(to collectionView: UICollectionView) {
    collectionView.register(StatsNTPWidgetCell.self)
    collectionView.register(RecapNTPBannerCell.self)
  }

  func collectionView(
    _ collectionView: UICollectionView,
    cellForItemAt indexPath: IndexPath
  ) -> UICollectionViewCell {
    if showsRecapBanner {
      let cell = collectionView.dequeueReusableCell(for: indexPath) as RecapNTPBannerCell
      cell.contentConfiguration = UIHostingConfiguration {
        RecapNTPBanner { [weak self] in
          self?.openBraveRecapPressed()
        } dismissPressed: { [weak self] in
          self?.dismissRecapBanner()
        }
        .frame(maxWidth: 640)
        .fixedSize(horizontal: false, vertical: true)
      }
      .margins(.all, 0)
      return cell
    }
    let cell = collectionView.dequeueReusableCell(for: indexPath) as StatsNTPWidgetCell
    cell.contentConfiguration = UIHostingConfiguration {
      StatsNTPWidget(
        isPrivateBrowsing: isPrivateBrowsing,
        stats: shieldStats,
        isBraveRecapEnabled: FeatureList.kBraveRecap.enabled
      ) { [weak self] in
        self?.openPrivacyHubPressed()
      } hidePrivacyHubPressed: { [weak self] in
        self?.hidePrivacyHubPressed()
      } openBraveRecapPressed: { [weak self] in
        self?.openBraveRecapPressed()
      }
      .frame(maxWidth: 640)
      .fixedSize(horizontal: false, vertical: true)
    }
    .margins(.all, 0)
    return cell
  }

  func collectionView(
    _ collectionView: UICollectionView,
    layout collectionViewLayout: UICollectionViewLayout,
    sizeForItemAt indexPath: IndexPath
  ) -> CGSize {
    var size = fittingSizeForCollectionView(collectionView, section: indexPath.section)
    size.height = 110
    return size
  }

  func collectionView(
    _ collectionView: UICollectionView,
    layout collectionViewLayout: UICollectionViewLayout,
    insetForSectionAt section: Int
  ) -> UIEdgeInsets {
    let insets = horizontalInsets(for: collectionView, maxWidth: 640, minimumInset: 16)
    return UIEdgeInsets(top: 8, left: insets.left, bottom: 8, right: insets.right)
  }
}

class RecapNTPBannerCell: StatsNTPWidgetCell {}

class StatsNTPWidgetCell: UICollectionViewCell, CollectionViewReusable {
  override func preferredLayoutAttributesFitting(
    _ layoutAttributes: UICollectionViewLayoutAttributes
  ) -> UICollectionViewLayoutAttributes {
    let attributes = layoutAttributes.copy() as! UICollectionViewLayoutAttributes
    attributes.size.height =
      systemLayoutSizeFitting(
        layoutAttributes.size,
        withHorizontalFittingPriority: .required,
        verticalFittingPriority: .fittingSizeLevel
      ).height
    return attributes
  }
}

struct StatsNTPWidget: View {
  var isPrivateBrowsing: Bool
  var stats: BraveGlobalShieldStats
  var isBraveRecapEnabled: Bool
  var showsMoreOptionsButton: Bool = true

  var openPrivacyHubPressed: () -> Void
  var hidePrivacyHubPressed: () -> Void
  var openBraveRecapPressed: () -> Void

  private struct StatLabeledContentStyle: LabeledContentStyle {
    func makeBody(configuration: Configuration) -> some View {
      VStack {
        configuration.content
          .font(.title2)
        configuration.label
          .font(.caption)
          .foregroundStyle(.white)
      }
      .frame(maxWidth: .infinity)
      .multilineTextAlignment(.center)
    }
  }

  var body: some View {
    Button {
      openPrivacyHubPressed()
    } label: {
      VStack(spacing: 8) {
        Label(Strings.PrivacyHub.privacyReportsTitle, braveSystemImage: "leo.shield.done-filled")
          .foregroundStyle(.white)
          .font(.footnote.weight(.semibold))
          .frame(maxWidth: .infinity, alignment: .leading)
        HStack {
          LabeledContent {
            Text(stats.adsAndTrackersBlocked.kFormattedNumber)
              .foregroundStyle(Color(braveSystemName: .primitiveOrange70))
          } label: {
            Text(Strings.Shields.shieldsAdAndTrackerStats.capitalized)
          }
          LabeledContent {
            Text(stats.dataSaved)
              .foregroundStyle(Color(braveSystemName: .primitiveBlurple70))
          } label: {
            Text(Strings.Shields.dataSavedStat)
          }
          LabeledContent {
            Text(stats.timeSaved)
              .foregroundStyle(.white)
          } label: {
            Text(Strings.Shields.shieldsTimeStats)
          }
        }
        .labeledContentStyle(StatLabeledContentStyle())
      }
      .padding()
      .frame(maxWidth: .infinity)
      .contentShape(.rect)
    }
    .buttonStyle(StatsButtonStyle())
    .overlay(alignment: .topTrailing) {
      if showsMoreOptionsButton {
        Menu {
          menuItems
        } label: {
          Image(braveSystemName: "leo.more.vertical")
            .font(.footnote.weight(.semibold))
            .foregroundStyle(.white)
            .padding()
            .contentShape(.rect)
        }
        .accessibilityLabel(Strings.PrivacyHub.moreOptionsAccessibilityLabel)
      }
    }
    .colorScheme(.dark)
    .contextMenu {
      menuItems
    }
    .disabled(isPrivateBrowsing)
    .dynamicTypeSize(.xSmall..<DynamicTypeSize.xLarge)
  }

  @ViewBuilder private var menuItems: some View {
    if isBraveRecapEnabled {
      Button {
        openBraveRecapPressed()
      } label: {
        Label(Strings.PrivacyHub.openBraveRecapActionTitle, braveSystemImage: "leo.history")
      }
    }
    Button {
      hidePrivacyHubPressed()
    } label: {
      Label(Strings.PrivacyHub.hidePrivacyHubWidgetActionTitle, braveSystemImage: "leo.eye.off")
    }
  }
}
