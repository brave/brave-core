// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveUI
import UIKit

/// A WebUI page presented from settings that lets the user manage their Email
/// Aliases.
final class EmailAliasesWebUIController: ChromeWebUIController {
  private let url = URL(string: "brave://email-aliases")!

  override init(profile: any Profile) {
    super.init(profile: profile)
    title = L10nUtils.string(messageId: .SETTINGS_EMAIL_ALIASES_LABEL)
    navigationItem.rightBarButtonItem = .doneButton { [unowned self] in
      dismiss(animated: true)
    }
  }

  override func viewDidLoad() {
    super.viewDidLoad()
    webView.load(URLRequest(url: url))
  }
}
