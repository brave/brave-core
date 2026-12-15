// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Favicon
import Strings
import SwiftUI

struct QuickSearchView: View {
  var isAiChatAvailable: Bool
  var items: [QuickSearchItem]
  var onSelection: (QuickSearchItem) -> Void
  var onOpenMore: () -> Void

  @Environment(\.horizontalSizeClass) private var horizontalSizeClass

  /// Each button pads its icon by 8 for a 44pt hit area, which already yields a 16pt visual gap on
  /// iPhone. iPad has the room to spread them out further.
  private var engineSpacing: CGFloat {
    horizontalSizeClass == .regular ? 16 : 0
  }

  @ViewBuilder
  private func quickSearchButton(_ item: QuickSearchItem) -> some View {
    switch item.source {
    case .aiChat:
      Button {
        onSelection(item)
      } label: {
        Image(braveSystemName: "leo.product.brave-leo")
          .font(.system(size: 20))
          .foregroundStyle(.white)
          .frame(width: 28.0, height: 28.0)
          .background(
            LinearGradient(braveSystemName: .iconsActive),
            in: .rect(cornerRadius: 8)
          )
          .padding(8)
          .contentShape(.rect)
      }
      .accessibilityLabel(item.accessibilityTitle)
    case .braveVertical(let vertical):
      Button {
        onSelection(item)
      } label: {
        vertical.icon
          .font(.system(size: 20))
          .foregroundStyle(LinearGradient(braveSystemName: .hero))
          .padding(4)
          .frame(width: 28.0, height: 28.0)
          .background(
            Color(braveSystemName: .containerBackground),
            in: .rect(cornerRadius: 8)
          )
          .padding(8)
          .contentShape(.rect)
      }
      .accessibilityLabel(item.accessibilityTitle)
      .buttonStyle(.plain)
    case .engine(let openSearchEngine):
      Button {
        onSelection(item)
      } label: {
        Image(uiImage: openSearchEngine.image)
          .resizable()
          .scaledToFit()
          .frame(width: 28.0, height: 28.0)
          .clipShape(.rect(cornerRadius: 8, style: .continuous))
          .padding(8)
          .contentShape(.rect)
      }
      .accessibilityLabel(item.accessibilityTitle)
    case .searchEngine(let searchEngine):
      Button {
        onSelection(item)
      } label: {
        Group {
          if let faviconPageURL = searchEngine.faviconPageURL {
            FaviconImage(url: faviconPageURL, isPrivateBrowsing: false)
          } else {
            Image(uiImage: Favicon.defaultImage)
              .resizable()
              .aspectRatio(contentMode: .fit)
          }
        }
        .frame(width: 28.0, height: 28.0)
        .clipShape(.rect(cornerRadius: 8, style: .continuous))
        .padding(8)
        .contentShape(.rect)
      }
      .accessibilityLabel(item.accessibilityTitle)
    }
  }

  var body: some View {
    HStack(spacing: 0) {
      if isAiChatAvailable {
        quickSearchButton(.init(source: .aiChat))
      }

      ScrollView(.horizontal, showsIndicators: false) {
        HStack(spacing: engineSpacing) {
          ForEach(items) { item in
            quickSearchButton(item)
          }
        }
      }
      .mask {
        HStack(spacing: 0) {
          Rectangle()
          LinearGradient(
            stops: [
              .init(color: .black, location: 0),
              .init(color: .black, location: 0.2),
              .init(color: .clear, location: 1),
            ],
            startPoint: .leading,
            endPoint: .trailing
          )
          .frame(width: 48)
        }
      }

      Spacer()

      Button {
        onOpenMore()
      } label: {
        Label(Strings.quickSearchEditAccessibility, braveSystemImage: "leo.more.horizontal")
          .labelStyle(.iconOnly)
          .font(.title3)
          .foregroundStyle(Color(braveSystemName: .iconDefault))
          .padding(12)
          .contentShape(.rect)
      }
      .padding(.horizontal, 4)
    }
    .padding(.horizontal, 8)
  }
}
