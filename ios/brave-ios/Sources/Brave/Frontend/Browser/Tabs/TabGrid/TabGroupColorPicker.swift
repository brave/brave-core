// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveStrings
import DesignSystem
import SwiftUI

/// A filled circle in a tab group's color
struct TabGroupColorDot: View {
  var color: TabGroupColor
  var size: CGFloat

  var body: some View {
    Circle()
      .fill(color.color)
      .frame(width: size, height: size)
  }
}

/// The group's color, which opens a row of the colors to pick from when tapped
struct TabGroupColorPickerButton: View {
  var color: TabGroupColor
  var didSelect: (TabGroupColor) -> Void

  @State private var isPickerPresented = false

  var body: some View {
    Button {
      isPickerPresented = true
    } label: {
      TabGroupColorDot(color: color, size: 14)
        // The dot is small, so the tappable area is larger than it
        .padding(.horizontal, 6)
        .padding(.vertical, 12)
        .contentShape(.rect)
    }
    .buttonStyle(.plain)
    .accessibilityLabel(Strings.TabGrid.groupColorAccessibilityLabel)
    .accessibilityValue(color.localizedName)
    .popover(isPresented: $isPickerPresented) {
      TabGroupColorPickerRow(selection: color) { newColor in
        isPickerPresented = false
        didSelect(newColor)
      }
      // Keeps the popover from becoming a sheet on iPhone
      .presentationCompactAdaptation(.popover)
    }
  }
}

/// Every color a group can have, as dots in a row. The current one has a ring around it.
private struct TabGroupColorPickerRow: View {
  var selection: TabGroupColor
  var didSelect: (TabGroupColor) -> Void

  var body: some View {
    HStack(spacing: 2) {
      ForEach(TabGroupColor.allCases) { color in
        Button {
          didSelect(color)
        } label: {
          TabGroupColorDot(color: color, size: 20)
            .padding(3)
            .overlay {
              if color == selection {
                Circle().strokeBorder(Color(braveSystemName: .textPrimary), lineWidth: 2)
              }
            }
            .padding(2)
            .contentShape(.circle)
        }
        .buttonStyle(.plain)
        .accessibilityLabel(color.localizedName)
        .accessibilityAddTraits(color == selection ? .isSelected : [])
      }
    }
    .padding(.horizontal, 8)
    .padding(.vertical, 6)
  }
}
