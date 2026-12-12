// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
@_spi(ChromiumWebViewAccess) import Web

class BraveRecapWebUIHelper: NSObject, TabObserver, BraveRecapPageHandler {
  private(set) weak var tab: (any TabState)?
  private var openTabHandler: (URL) -> Void

  init?(tab: some TabState, openTabHandler: @escaping (URL) -> Void) {
    if !tab.isChromiumTab {
      return nil
    }
    self.tab = tab
    self.openTabHandler = openTabHandler
    super.init()
    tab.addObserver(self)
  }

  deinit {
    tab?.removeObserver(self)
  }

  // MARK: - TabObserver

  func tabDidCreateWebView(_ tab: some TabState) {
    BraveWebView.from(tab: tab)?.braveRecapPageHandler = self
  }

  func tabWillBeDestroyed(_ tab: some TabState) {
    tab.removeObserver(self)
  }

  // MARK: - BraveRecapPageHandler

  func openTab(_ url: URL) {
    openTabHandler(url)
  }
}

extension TabDataValues {
  private struct BraveRecapWebUIHelperKey: TabDataKey {
    static var defaultValue: BraveRecapWebUIHelper? = nil
  }

  var braveRecapWebUIHelper: BraveRecapWebUIHelper? {
    get { self[BraveRecapWebUIHelperKey.self] }
    set { self[BraveRecapWebUIHelperKey.self] = newValue }
  }
}
