// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveUI
import UIKit

/// A WebUI page presented from settings that lets the user manage their Email
/// Aliases. When its page asks for another screen (e.g. the Brave Account
/// settings), it dismisses itself to make way for it.
final class EmailAliasesWebUIController: ChromeWebUIController,
  BraveAccountScreenOpenerBridge
{
  private let profile: any Profile
  private let url = URL(string: "brave://email-aliases")!

  override init(profile: any Profile) {
    self.profile = profile
    super.init(profile: profile)
    title = L10nUtils.string(messageId: .SETTINGS_EMAIL_ALIASES_LABEL)
    navigationItem.rightBarButtonItem = .doneButton { [unowned self] in
      dismiss(animated: true)
    }
  }

  override func viewDidLoad() {
    super.viewDidLoad()
    webView.braveAccountScreenOpener = self
    webView.load(URLRequest(url: url))
  }

  // MARK: - BraveAccountScreenOpenerBridge

  // Called from the WebUI when the sign in row asks for the dialog to be opened
  // over it.
  func openBraveAccountDialog(dialogMode: BraveAccount.DialogMode) {
    guard
      let dialog = BraveAccountWebUIController(
        screen: .dialog(dialogMode),
        profile: profile
      )
    else { return }
    present(UINavigationController(rootViewController: dialog), animated: true)
  }

  // Called from a WebUI page that only links to `page`, which opens in its
  // place.
  func openSettingsPage(page: BraveAccount.SettingsPage) {
    // This page is the Email Aliases page, so there is nothing to open for it.
    guard page != .emailAliases,
      let presenter = presentingViewController,
      let next = BraveAccountWebUIController(
        screen: .settingsPage(page),
        profile: profile
      )
    else { return }
    dismiss(animated: true) {
      presenter.present(UINavigationController(rootViewController: next), animated: true)
    }
  }
}
