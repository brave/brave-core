// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveStrings
import BraveUI
import DesignSystem
import Strings
import SwiftUI

public struct StatsButtonStyle: ButtonStyle {
  @Environment(\.isEnabled) private var isEnabled

  public init() {}

  public func makeBody(configuration: Configuration) -> some View {
    configuration.label
      .osAvailabilityModifiers { content in
        if #available(iOS 26.0, *) {
          content
            .glassEffect(.regular.interactive(isEnabled), in: .rect(cornerRadius: 16))
        } else {
          content
            .background(.thinMaterial, in: .rect(cornerRadius: 16))
            .animation(.spring(response: 0.3, dampingFraction: 0.8)) { content in
              content.scaleEffect(configuration.isPressed ? 0.95 : 1)
            }
        }
      }
  }
}

public struct RecapNTPBanner: View {
  var openRecapPressed: () -> Void
  var dismissPressed: () -> Void

  @ScaledMetric private var imageSize: CGFloat = 64

  public init(
    openRecapPressed: @escaping () -> Void,
    dismissPressed: @escaping () -> Void
  ) {
    self.openRecapPressed = openRecapPressed
    self.dismissPressed = dismissPressed
  }

  private var description: AttributedString {
    var action = AttributedString(Strings.Shields.recapNTPBannerAction)
    action.underlineStyle = .single
    return AttributedString("\(Strings.Shields.recapNTPBannerDescription) ") + action
  }

  public var body: some View {
    Button {
      openRecapPressed()
    } label: {
      HStack(spacing: 12) {
        Image("brave_recap_badge", bundle: .module)
          .resizable()
          .aspectRatio(contentMode: .fit)
          .frame(width: imageSize, height: imageSize)
        VStack(alignment: .leading, spacing: 2) {
          Text(Strings.Shields.recapNTPBannerTitle)
            .font(.subheadline.weight(.semibold))
          Text(description)
            .font(.footnote)
        }
        .multilineTextAlignment(.leading)
      }
      .foregroundStyle(.white)
      .frame(maxWidth: .infinity, alignment: .leading)
      .padding()
      .padding(.trailing, 32)
      .contentShape(.rect)
    }
    .buttonStyle(StatsButtonStyle())
    .overlay(alignment: .topTrailing) {
      Button {
        dismissPressed()
      } label: {
        Label(Strings.close, braveSystemImage: "leo.close")
          .labelStyle(.iconOnly)
          .foregroundStyle(.white)
          .font(.footnote.weight(.semibold))
          .padding(12)
          .contentShape(.rect)
      }
    }
    .colorScheme(.dark)
    .dynamicTypeSize(.xSmall..<DynamicTypeSize.xLarge)
  }
}
