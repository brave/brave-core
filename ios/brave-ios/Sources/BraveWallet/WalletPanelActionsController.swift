// Copyright 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import Foundation
import SwiftUI
import UIKit

class WalletPanelActionsController: UIHostingController<WalletActionsView> {
  init(
    handlePanelActionInWebUI: @escaping (WalletActionDestination) -> Void
  ) {
    super.init(
      rootView: WalletActionsView(
        action: { destination in
          handlePanelActionInWebUI(destination)
        }
      )
    )

    // Presented as a popover in regular width environments, adapting to a sheet in compact width.
    // The adaptive sheet must be configured prior to presentation for its detents to be respected.
    modalPresentationStyle = .popover
    if let popover = popoverPresentationController {
      let sheet = popover.adaptiveSheetPresentationController
      sheet.detents = [
        .custom { [weak self] context in
          guard let height = self?.viewIfLoaded?.intrinsicContentSize.height, height > 0 else {
            return context.maximumDetentValue
          }
          return height
        },
        .large(),
      ]
      sheet.prefersGrabberVisible = false
      sheet.prefersEdgeAttachedInCompactHeight = true
    }
  }

  private var sheetController: UISheetPresentationController? {
    sheetPresentationController
      ?? popoverPresentationController?.adaptiveSheetPresentationController
  }

  required init?(coder: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  public override func viewDidLoad() {
    super.viewDidLoad()

    view.backgroundColor = UIColor(braveSystemName: .containerBackground)
    popoverPresentationController?.backgroundColor = .clear
  }

  public override func viewIsAppearing(_ animated: Bool) {
    super.viewIsAppearing(animated)

    preferredContentSize = CGSize(width: 375, height: view.intrinsicContentSize.height)
    sheetController?.invalidateDetents()
  }
}
