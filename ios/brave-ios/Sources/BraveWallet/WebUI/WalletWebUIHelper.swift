// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
@_spi(ChromiumWebViewAccess) import Web

public class WalletWebUIHelper: NSObject, TabObserver, WalletPageHandler {
  private(set) weak var tab: (any TabState)?
  private var showApprovePanelUIHandler: (((_ tab: (any TabState)?) -> Void))?
  private var showWalletBackUpHandler: (() -> Void)?
  private var unlockWalletHandler: (() -> Void)?
  private var showOnboardingHandler: ((Bool) -> Void)?
  private var openWalletHomeHandler: (() -> Void)?
  private var scanAddressQRCodeHandler: ((@escaping (String) -> Void) -> Void)?
  private var openTabHandler: ((URL) -> Void)?
  private var openBlockExplorerHandler: ((URL) -> Void)?

  public init?(
    tab: some TabState,
    showApprovePanelUIHandler: ((_ tab: (any TabState)?) -> Void)?,
    showWalletBackUpHandler: (() -> Void)?,
    unlockWalletHandler: (() -> Void)?,
    showOnboardingHandler: ((Bool) -> Void)?,
    openWalletHomeHandler: (() -> Void)?,
    scanAddressQRCodeHandler: ((@escaping (String) -> Void) -> Void)?,
    openTabHandler: ((URL) -> Void)?,
    openBlockExplorerHandler: ((URL) -> Void)?
  ) {
    if !tab.isChromiumTab {
      return nil
    }
    self.tab = tab
    self.showApprovePanelUIHandler = showApprovePanelUIHandler
    self.showWalletBackUpHandler = showWalletBackUpHandler
    self.unlockWalletHandler = unlockWalletHandler
    self.showOnboardingHandler = showOnboardingHandler
    self.openWalletHomeHandler = openWalletHomeHandler
    self.scanAddressQRCodeHandler = scanAddressQRCodeHandler
    self.openTabHandler = openTabHandler
    self.openBlockExplorerHandler = openBlockExplorerHandler
    super.init()
    tab.addObserver(self)
  }

  deinit {
    tab?.removeObserver(self)
  }

  // MARK: - TabObserver

  public func tabDidCreateWebView(_ tab: some TabState) {
    BraveWebView.from(tab: tab)?.walletPageHandler = self
  }

  public func tabWillBeDestroyed(_ tab: some TabState) {
    tab.removeObserver(self)
  }

  // MARK: - WalletPageHandler
  public func showApprovePanelUI() {
    showApprovePanelUIHandler?(tab)
  }

  public func showWalletBackupUI() {
    showWalletBackUpHandler?()
  }

  public func unlockWalletUI() {
    unlockWalletHandler?()
  }

  public func showOnboarding(_ isNewWallet: Bool) {
    showOnboardingHandler?(isNewWallet)
  }

  public func openWalletHome() {
    openWalletHomeHandler?()
  }

  public func scanAddressQRCode(_ completion: @escaping (String) -> Void) {
    scanAddressQRCodeHandler?(completion)
  }

  public func openTab(_ url: URL) {
    openTabHandler?(url)
  }

  public func openBlockExplorerURL(_ url: URL) {
    openBlockExplorerHandler?(url)
  }
}

extension TabDataValues {
  private struct WalletWebUIHelperKey: TabDataKey {
    static var defaultValue: WalletWebUIHelper? = nil
  }

  public var walletWebUIHelper: WalletWebUIHelper? {
    get { self[WalletWebUIHelperKey.self] }
    set { self[WalletWebUIHelperKey.self] = newValue }
  }
}
