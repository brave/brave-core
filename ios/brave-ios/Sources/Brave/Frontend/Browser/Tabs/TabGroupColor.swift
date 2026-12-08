// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveStrings
import Shared
import SwiftUI
import UIKit

/// The colors a tab group can have.
///
/// Raw values are Chromium's `TabGroupColorId`, which is what is persisted and synced. Do not
/// change or reuse them.
enum TabGroupColor: Int16, CaseIterable, Identifiable {
  case grey = 0
  case blue = 1
  case red = 2
  case yellow = 3
  case green = 4
  case pink = 5
  case purple = 6
  case cyan = 7
  case orange = 8

  var id: Int16 { rawValue }

  /// The color for a persisted or synced value. Anything unknown is grey.
  init(storedValue: Int16) {
    self = TabGroupColor(rawValue: storedValue) ?? .grey
  }

  /// The color to draw, matching the palette Chromium uses for tab groups
  var uiColor: UIColor {
    let (light, dark): (Int, Int) =
      switch self {
      case .grey: (0x5F6368, 0x9AA0A6)
      case .blue: (0x1A73E8, 0x8AB4F8)
      case .red: (0xD93025, 0xF28B82)
      case .yellow: (0xF9AB00, 0xFDD663)
      case .green: (0x188038, 0x81C995)
      case .pink: (0xD01884, 0xFF8BCB)
      case .purple: (0x9334E6, 0xC58AF9)
      case .cyan: (0x007B83, 0x78D9EC)
      case .orange: (0xFA903E, 0xFCAD70)
      }
    return UIColor { traits in
      UIColor(rgb: traits.userInterfaceStyle == .dark ? dark : light)
    }
  }

  /// This color mixed into `base`, so that what is drawn over it stays as legible as it is over
  /// `base`. `fraction` is how much of this color there is, from 0 to 1.
  func blended(over base: UIColor, fraction: CGFloat) -> UIColor {
    UIColor { [uiColor] traits in
      let base = Self.components(of: base.resolvedColor(with: traits))
      let tint = Self.components(of: uiColor.resolvedColor(with: traits))
      return UIColor(
        red: base.red + (tint.red - base.red) * fraction,
        green: base.green + (tint.green - base.green) * fraction,
        blue: base.blue + (tint.blue - base.blue) * fraction,
        alpha: 1
      )
    }
  }

  private static func components(
    of color: UIColor
  ) -> (red: CGFloat, green: CGFloat, blue: CGFloat) {
    var (red, green, blue): (CGFloat, CGFloat, CGFloat) = (0, 0, 0)
    color.getRed(&red, green: &green, blue: &blue, alpha: nil)
    return (red, green, blue)
  }

  var color: Color {
    Color(uiColor: uiColor)
  }

  var localizedName: String {
    switch self {
    case .grey: Strings.TabGrid.groupColorGrey
    case .blue: Strings.TabGrid.groupColorBlue
    case .red: Strings.TabGrid.groupColorRed
    case .yellow: Strings.TabGrid.groupColorYellow
    case .green: Strings.TabGrid.groupColorGreen
    case .pink: Strings.TabGrid.groupColorPink
    case .purple: Strings.TabGrid.groupColorPurple
    case .cyan: Strings.TabGrid.groupColorCyan
    case .orange: Strings.TabGrid.groupColorOrange
    }
  }
}
