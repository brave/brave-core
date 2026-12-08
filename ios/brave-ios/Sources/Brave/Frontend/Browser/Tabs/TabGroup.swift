// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Foundation

/// A named collection of tabs. Membership is owned by `TabManager`, which maps tab ids to a group.
struct TabGroup: Identifiable, Hashable {
  let id: UUID
  var title: String
  var color: TabGroupColor = .grey

  // A group is the same group when renamed or recolored
  static func == (lhs: Self, rhs: Self) -> Bool {
    lhs.id == rhs.id
  }

  func hash(into hasher: inout Hasher) {
    hasher.combine(id)
  }
}
