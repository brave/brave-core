// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveVPN
import Foundation
import SwiftUI

public enum BrowserMenuPresentation {
  case settings
  case vpnRegionPicker
}

public class BrowserMenuController: UIHostingController<BrowserMenu> {
  public init(
    actions: [Action],
    handlePresentation: @escaping (BrowserMenuPresentation) -> Void
  ) {
    super.init(
      rootView: BrowserMenu(
        model: .init(
          actions: actions,
          vpnStatus: .liveVPNStatus,
          vpnStatusPublisher: .liveVPNStatus
        ),
        handlePresentation: handlePresentation
      )
    )
    rootView.onShowAllActions = { [weak self] in
      guard let self else { return }
      if let sheetController {
        sheetController.animateChanges {
          sheetController.selectedDetentIdentifier = .large
        }
      }
      preferredContentSize.height = view.intrinsicContentSize.height
    }

    // Presented as a popover in regular width environments, adapting to a sheet in compact width.
    // The adaptive sheet must be configured prior to presentation for its detents to be respected.
    modalPresentationStyle = .popover
    if let popover = popoverPresentationController {
      popover.popoverLayoutMargins = .init(equalInset: 4)
      popover.permittedArrowDirections = [.up, .down]

      let sheet = popover.adaptiveSheetPresentationController
      sheet.detents = [
        .custom { [weak self] context in
          guard let height = self?.viewIfLoaded?.intrinsicContentSize.height, height > 0 else {
            return context.maximumDetentValue * 0.7
          }
          return min(context.maximumDetentValue * 0.7, height)
        },
        .large(),
      ]
      sheet.prefersGrabberVisible = true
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

    view.backgroundColor = .clear
    popoverPresentationController?.backgroundColor = .clear
  }

  public override func viewIsAppearing(_ animated: Bool) {
    super.viewIsAppearing(animated)

    preferredContentSize = CGSize(width: 375, height: view.intrinsicContentSize.height)
    sheetController?.invalidateDetents()
  }
}
