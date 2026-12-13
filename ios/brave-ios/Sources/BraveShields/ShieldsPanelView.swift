// Copyright 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShared
import BraveStrings
import BraveUI
import DesignSystem
import Favicon
import Strings
import SwiftUI

public struct ShieldsPanelView: View {
  /// Called with the height required to display the panel's contents without scrolling
  public var onContentHeightChanged: ((CGFloat) -> Void)?

  private let url: URL
  private let displayHost: String
  @ObservedObject private var viewModel: ShieldsPanelViewModel
  private var action: (ShieldsPanelAction) -> Void
  @Environment(\.dismiss) private var dismiss
  @Environment(\.accessibilityVoiceOverEnabled) private var isVoiceOverEnabled

  @ScaledMetric private var faviconCircleSize = 32

  public init(
    url: URL,
    viewModel: ShieldsPanelViewModel,
    action: @escaping (ShieldsPanelAction) -> Void
  ) {
    self.url = url
    self.viewModel = viewModel
    self.action = action
    self.displayHost =
      "\u{200E}\(URLFormatter.formatURLOrigin(forDisplayOmitSchemePathAndTrivialSubdomains: url.strippingBlobURLAuth.absoluteString))"
  }

  @AppStorage("advancedShieldsExpanded") private var isAdvancedControlsExpanded: Bool = false

  public var body: some View {
    NavigationStack {
      Form {
        shieldsToggle
          .osAvailabilityModifiers {
            // we only want to tweak horizontal when possible
            // 4pts horizontal padding so the toggle isn't cut off
            if #available(iOS 26, *) {
              $0.listRowInsets([.horizontal], 4)
            } else {
              $0.listRowInsets(EdgeInsets(top: 8, leading: 4, bottom: 8, trailing: 4))
            }
          }
          .listRowBackground(Color.clear)
          .onChange(of: viewModel.shieldsEnabled) { _, _ in
            action(.changedShieldSettings)
          }

        if viewModel.shieldsEnabled {
          shieldsUpView
        } else {
          shieldsDownView
        }
      }
      .listSectionSpacing(.compact)
      // navigation bar shown when voice over is enabled, less top padding needed
      .contentMargins(.top, isVoiceOverEnabled ? 8 : 16, for: .scrollContent)
      // `isAdvancedControlsExpanded` is backed by UserDefaults, so it's change
      // lands outside of a `withAnimation` transaction. Need to animate off
      // value instead.
      .animation(.default, value: isAdvancedControlsExpanded)
      // A `Form` has no usable ideal size (it always fills its container),
      // so pull height from underlying ScrollView instead.
      .onScrollGeometryChange(for: CGFloat.self) { geometry in
        // Insets include the navigation bar, which sits outside the content
        geometry.contentSize.height + geometry.contentInsets.top
      } action: { _, height in
        onContentHeightChanged?(height)
      }
      .navigationTitle(Strings.Shields.shieldsPanelTitle)
      .navigationBarTitleDisplayMode(.inline)
      .toolbarVisibility(isVoiceOverEnabled ? .visible : .hidden, for: .navigationBar)
      .toolbar {
        if isVoiceOverEnabled {
          ToolbarItem(placement: .confirmationAction) {
            if #available(iOS 26.0, *) {
              Button(role: .close) {
                dismiss()
              } label: {
                Label(Strings.done, braveSystemImage: "leo.check.normal")
              }
            } else {
              Button {
                dismiss()
              } label: {
                Label(Strings.done, braveSystemImage: "leo.check.normal")
                  .labelStyle(.titleOnly)
              }
            }
          }
        }
      }
    }
    .environment(
      \.openURL,
      .init(handler: { [action] url in
        action(.openURLInNewTab(url))
        return .handled
      })
    )
  }

  @ViewBuilder private var shieldsUpView: some View {
    Section {
      HStack {
        Text(viewModel.stats.total, format: .number)
          .font(.title2.weight(.semibold))
        Text(Strings.Shields.trackersAdsAndMoreBlocked)
      }
      .accessibilityElement(children: .combine)
    } footer: {
      if !viewModel.isAdvancedControlsEnabled {
        // display footer still when advanced controls disabled
        footerView
      }
    }

    if viewModel.isAdvancedControlsEnabled {
      Section {
        DisclosureGroup(isExpanded: $isAdvancedControlsExpanded) {
          advancedShieldsSection
        } label: {
          Text(Strings.Shields.advancedControls)
            .foregroundStyle(Color(braveSystemName: .textPrimary))
            .frame(maxWidth: .infinity, alignment: .leading)
        }
        .disclosureGroupStyle(ShieldsPanelDisclosureStyle())
      } footer: {
        footerView
      }
    }
  }

  @ViewBuilder private var shieldsToggle: some View {
    Toggle(isOn: $viewModel.shieldsEnabled) {
      AccessibilityHStack {
        FaviconImage(
          url: url,
          isPrivateBrowsing: viewModel.isPrivateBrowsing
        )
        .padding(8)
        .frame(width: faviconCircleSize, height: faviconCircleSize)
        .background(
          Color(braveSystemName: .pageBackground)
            .shadow(.drop(color: Color(braveSystemName: .elevationSecondary), radius: 2, y: 1))
            .shadow(.drop(color: Color(braveSystemName: .elevationSecondary), radius: 3, y: 1)),
          in: .circle
        )
        VStack(alignment: .leading) {
          URLElidedText(text: displayHost)
            .font(.title2.weight(.semibold))
            .foregroundStyle(viewModel.shieldsEnabled ? .primary : .secondary)
            // keep text centred for AccessibilityHStack when isAccessibilitySize
            .frame(maxWidth: .infinity)
            .multilineTextAlignment(.center)
          Text(
            LocalizedStringKey(
              viewModel.shieldsEnabled
                ? Strings.Shields.shieldsUpForSite : Strings.Shields.shieldsDownForSite
            )
          )
          .font(.footnote)
          .foregroundStyle(.secondary)
          // keep text centred for AccessibilityHStack when isAccessibilitySize
          .frame(maxWidth: .infinity)
          .multilineTextAlignment(.center)
        }
      }
    }
    .tint(Color(braveSystemName: .primary40))
  }

  @ViewBuilder private var footerView: some View {
    Text(
      LocalizedStringKey(
        String.localizedStringWithFormat(
          Strings.Shields.siteSeemsBroken,
          URL.Brave.privacyFeatures.absoluteString
        )
      )
    )
    .foregroundStyle(Color.secondary)
    .font(.caption)
  }

  @ViewBuilder private var advancedShieldsSection: some View {
    Picker(selection: $viewModel.blockAdsAndTrackingLevel) {
      ForEach(ShieldLevel.allCases) { level in
        Text(level.localizedTitle)
          .tag(level)
      }
    } label: {
      Text(Strings.Shields.trackersAndAdsBlocking)
    }
    .onChange(of: viewModel.blockAdsAndTrackingLevel) { _, _ in
      action(.changedShieldSettings)
    }

    Toggle(Strings.Shields.blockScripts, isOn: $viewModel.blockScripts)
      .tint(Color(braveSystemName: .primary40))
      .onChange(of: viewModel.blockScripts) { _, _ in
        action(.changedShieldSettings)
      }

    Toggle(Strings.Shields.fingerprintingProtection, isOn: $viewModel.fingerprintProtection)
      .tint(Color(braveSystemName: .primary40))
      .onChange(of: viewModel.fingerprintProtection) { _, _ in
        action(.changedShieldSettings)
      }

    Toggle(
      Strings.Shields.sameDomainNavigationOnly,
      isOn: $viewModel.sameDomainNavigationOnly
    )
    .tint(Color(braveSystemName: .primary40))

    if viewModel.isShredEnabled {
      NavigationLink {
        ShredSiteSettingsView(viewModel: viewModel) {
          action(.shredSiteData)
        }
      } label: {
        HStack {
          Text(Strings.Shields.shredSiteData)
            .multilineTextAlignment(.leading)
          Spacer()
          Text(viewModel.autoShredLevel.localizedTitle)
            .multilineTextAlignment(.trailing)
            .foregroundStyle(.secondary)
        }
      }
    }

    // The element picker is driven by a Chromium JavaScriptFeature, which is
    // only wired up under the profile web view configuration.
    if FeatureList.kUseProfileWebViewConfiguration.enabled,
      FeatureList.kBraveShieldsElementPicker.enabled,
      !viewModel.isPrivateBrowsing
    {
      Button {
        action(.blockElement)
      } label: {
        Text(Strings.Shields.blockElementButtonTitle)
          .frame(maxWidth: .infinity, alignment: .leading)
          .multilineTextAlignment(.leading)
          .contentShape(Rectangle())
      }
      .buttonStyle(.plain)
    }

    if viewModel.hasBlockedElements {
      Button {
        action(.clearBlockedElements)
      } label: {
        HStack {
          Text(Strings.Shields.clearBlockedElementsButtonTitle)
            .frame(maxWidth: .infinity, alignment: .leading)
            .multilineTextAlignment(.leading)
            .contentShape(Rectangle())
          Spacer()
          if viewModel.isClearingBlockedElements {
            ProgressView()
          }
        }
      }
      .buttonStyle(.plain)
      .disabled(viewModel.isClearingBlockedElements)
    }

    if FeatureList.kBraveIOSDebugAdblock.enabled {
      NavigationLink {
        AdblockBlockedRequestsView(
          url: url.baseDomain ?? url.absoluteDisplayString,
          blockedRequests: viewModel.blockedRequests
        )
      } label: {
        Text(Strings.Shields.blockedRequestsTitle)
          .frame(maxWidth: .infinity, alignment: .leading)
          .multilineTextAlignment(.leading)
      }
    }

    Button {
      action(.navigate(.globalShields, dismiss: true))
    } label: {
      Label(Strings.Shields.shieldsGlobalSettingsButtonTitle, braveSystemImage: "leo.launch")
        .labelStyle(RightIconLabelStyle())
        .contentShape(Rectangle())
    }
    .buttonStyle(.plain)
  }

  @ViewBuilder private var shieldsDownView: some View {
    Section {
      HStack {
        Text(Strings.Shields.siteNotWorkingCorrectly)
        Spacer()
        Button {
          action(.navigate(.reportBrokenSite, dismiss: true))
        } label: {
          Text(Strings.Shields.reportBrokenSiteButtonTitle)
        }
        .buttonStyle(.filled)
      }
    }
  }
}

struct ShieldsPanelDisclosureStyle: DisclosureGroupStyle {
  func makeBody(configuration: Configuration) -> some View {
    Button {
      configuration.isExpanded.toggle()
    } label: {
      HStack {
        configuration.label
        Image(braveSystemName: "leo.carat.down")
          .font(.body)
          .rotationEffect(.degrees(configuration.isExpanded ? -180 : 0))
      }
      .contentShape(Rectangle())
    }
    .buttonStyle(.plain)

    if configuration.isExpanded {
      configuration.content
        .transition(
          .asymmetric(
            insertion: .move(edge: .top).combined(with: .opacity),
            removal: .identity
          )
        )
    }
  }
}

private struct RightIconLabelStyle: LabelStyle {
  func makeBody(configuration: Configuration) -> some View {
    HStack {
      configuration.title
      Spacer()
      configuration.icon
    }
  }
}

public class ShieldsPanelViewController: UIHostingController<ShieldsPanelView> {
  public init(
    url: URL,
    viewModel: ShieldsPanelViewModel,
    action: @escaping (ShieldsPanelAction) -> Void
  ) {
    super.init(
      rootView: ShieldsPanelView(
        url: url,
        viewModel: viewModel,
        action: action
      )
    )
    rootView.onContentHeightChanged = { [weak self] height in
      self?.updateContentHeight(height)
    }

    // Presented as a popover in regular width environments, adapting to a sheet in compact width.
    // The adaptive sheet must be configured prior to presentation for its detents to be respected.
    modalPresentationStyle = .popover
    if let popover = popoverPresentationController {
      popover.popoverLayoutMargins = .init(equalInset: 4)
      popover.permittedArrowDirections = [.up, .down]

      let sheet = popover.adaptiveSheetPresentationController
      sheet.detents = [
        .custom(identifier: .fitsContent) { [weak self] context in
          guard let height = self?.contentHeight, height > 0 else {
            return context.maximumDetentValue
          }
          return min(context.maximumDetentValue, height)
        },
        .large(),
      ]
      sheet.prefersGrabberVisible = true
      sheet.prefersEdgeAttachedInCompactHeight = true
    }
  }

  @MainActor required dynamic init?(coder aDecoder: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  /// The height the panel's contents need, as measured by SwiftUI. Zero until the first measurement
  /// lands.
  private var contentHeight: CGFloat = 0

  private var sheetController: UISheetPresentationController? {
    sheetPresentationController
      ?? popoverPresentationController?.adaptiveSheetPresentationController
  }

  private func updateContentHeight(_ height: CGFloat) {
    // Ignore rounding differences during a resize to avoid needlessly
    // invalidating detents
    guard height > 0, abs(height - contentHeight) > 1 else { return }
    let isFirstMeasurement = contentHeight == 0
    contentHeight = height
    preferredContentSize = CGSize(width: 375, height: height)
    guard let sheetController else { return }
    if isFirstMeasurement {
      sheetController.invalidateDetents()
    } else {
      sheetController.animateChanges {
        sheetController.invalidateDetents()
      }
    }
  }
}

extension UISheetPresentationController.Detent.Identifier {
  fileprivate static let fitsContent: Self = .init("fitsContent")
}

/// HStack unless using an accessibility text size, then uses a VStack
private struct AccessibilityHStack<Content: View>: View {

  let content: Content
  @Environment(\.dynamicTypeSize) private var dynamicTypeSize

  init(@ViewBuilder content: () -> Content) {
    self.content = content()
  }

  var body: some View {
    if dynamicTypeSize.isAccessibilitySize {
      VStack {
        content
      }
    } else {
      HStack {
        content
      }
    }
  }
}
