// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import SwiftUI
import UIKit
import Web

class TabGridItemCell: UICollectionViewCell {
  let model: TabGridItemViewModel = .init()
  var actionHandler: ((TabGridItemView.Action) -> Void)?
  var isPrivateBrowsing: Bool = false {
    didSet {
      model.isPrivateBrowsing = isPrivateBrowsing
    }
  }

  override init(frame: CGRect) {
    super.init(frame: .zero)

    contentConfiguration = UIHostingConfiguration {
      TabGridItemView(
        viewModel: model,
        actionHandler: { [unowned self] in
          handleAction($0)
        }
      )
    }
    .margins(.all, 0)

    addInteraction(swipeToClose)
  }

  private(set) lazy var swipeToClose = SwipeToCloseInteraction(
    swipingDidChange: { [unowned self] in
      model.isSwipingToClose = $0
    },
    didClose: { [unowned self] in
      handleAction(.closedTab)
    }
  )

  @available(*, unavailable)
  required init(coder: NSCoder) {
    fatalError()
  }

  override func prepareForReuse() {
    super.prepareForReuse()
    model.reset()
    swipeToClose.reset()
  }

  func configure(with tab: some TabState) {
    model.configure(with: tab)
  }

  private func handleAction(_ action: TabGridItemView.Action) {
    actionHandler?(action)
  }

  override var isSelected: Bool {
    didSet {
      model.isSelectedInEditMode = isSelected
    }
  }
}
