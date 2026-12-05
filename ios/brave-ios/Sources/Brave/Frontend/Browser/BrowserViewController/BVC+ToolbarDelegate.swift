// Copyright 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import AVFoundation
import BraveCore
import BraveNews
import BraveShared
import BraveShields
import BraveStrings
import BraveTor
import BraveUI
import BraveWallet
import BraveWidgetsModels
import BrowserMenu
import CertificateUtilities
import Combine
import Data
import Lottie
import Onboarding
import OrderedCollections
import Playlist
import Preferences
import Shared
import SpeechRecognition
import SwiftUI
import Web
import os.log

// MARK: - TopToolbarDelegate

extension BrowserViewController: TopToolbarDelegate, SearchContainerViewControllerDelegate {

  func showTabTray() {
    if tabManager.tabsForCurrentMode.isEmpty {
      return
    }
    clearPageZoomDialog()

    if tabManager.selectedTab == nil {
      tabManager.selectTab(tabManager.tabsForCurrentMode.first)
    }
    if let tab = tabManager.selectedTab {
      screenshotHelper.takeScreenshot(tab)
    }

    isTabTrayActive = true

    let tabTrayController = TabGridHostingController(
      tabManager: tabManager,
      historyModel: HistoryModel(
        api: self.profileController.historyAPI,
        tabManager: self.tabManager,
        toolbarUrlActionsDelegate: self,
        dismiss: { [weak self] in self?.dismiss(animated: true) },
        askForAuthentication: self.askForLocalAuthentication,
        serpMetrics: SerpMetricsServiceFactory.get(profile: self.profileController.profile)
      ),
      openTabsModel: profileController.openTabsAPI,
      toolbarUrlActionsDelegate: self,
      profileController: profileController,
      windowProtection: windowProtection,
      didAddTab: { [weak self] in
        if Preferences.General.openKeyboardOnNTPSelection.value {
          self?.focusURLBar()
        }
      }
    )
    tabTrayController.modalPresentationStyle = .fullScreen
    if !UIAccessibility.isReduceMotionEnabled {
      tabTrayController.transitioningDelegate = tabTrayController
    }
    present(tabTrayController, animated: true)
  }

  func topToolbarDidPressReload(_ topToolbar: TopToolbarView) {
    if let url = tabManager.selectedTab?.visibleURL {
      if let decentralizedDNSHelper = decentralizedDNSHelperFor(url: url) {
        topToolbarDidPressReloadTask?.cancel()
        topToolbarDidPressReloadTask = Task { @MainActor in
          let result = await decentralizedDNSHelper.lookup(
            domain: url.schemelessAbsoluteDisplayString
          )
          guard !Task.isCancelled else { return }  // user pressed stop, or typed new url
          switch result {
          case .loadInterstitial(let service):
            showWeb3ServiceInterstitialPage(service: service, originalURL: url)
          case .load(let resolvedURL):
            if resolvedURL.isIPFSScheme,
              let resolvedIPFSURL = IpfsAPI.resolveGatewayUrl(for: resolvedURL)
            {
              tabManager.selectedTab?.loadRequest(URLRequest(url: resolvedIPFSURL))
            } else {
              tabManager.selectedTab?.loadRequest(URLRequest(url: resolvedURL))
            }
          case .none:
            tabManager.selectedTab?.reload()
          }
        }
      } else {
        tabManager.selectedTab?.reload()
      }
    } else {
      tabManager.selectedTab?.reload()
    }
  }

  func topToolbarDidPressOnionLocation(_ topToolbar: TopToolbarView) {
    guard Preferences.Privacy.torEnabled.value else { return }
    guard let tab = tabManager.selectedTab,
      let url = tab.onionLocation
    else { return }
    let open = { [weak self, weak tab] in
      guard let self, let tab, self.tabManager.selectedTab === tab,
        tab.onionLocation == url, Preferences.Privacy.torEnabled.value
      else { return }
      let onionTab = self.tabManager.addTorTab(URLRequest(url: url), afterTab: tab)
      self.tabManager.selectTab(onionTab)
    }
    if !tab.isPrivate, Preferences.Privacy.privateBrowsingLock.value {
      askForLocalAuthentication { success, _ in
        if success { open() }
      }
    } else {
      open()
    }
  }

  func topToolbarDidPressStop(_ topToolbar: TopToolbarView) {
    stopTabToolbarLoading()
  }

  func topToolbarDidLongPressReloadButton(_ topToolbar: TopToolbarView, from button: UIButton) {
    guard let tab = tabManager.selectedTab, let url = tab.visibleURL, !url.isLocal,
      !url.isInternalURL(for: .readermode)
    else { return }

    let alert = UIAlertController(title: nil, message: nil, preferredStyle: .actionSheet)
    alert.addAction(UIAlertAction(title: Strings.cancelButtonTitle, style: .cancel, handler: nil))

    let toggleActionTitle =
      tab.currentUserAgentType == .desktop
      ? Strings.appMenuViewMobileSiteTitleString : Strings.appMenuViewDesktopSiteTitleString
    alert.addAction(
      UIAlertAction(
        title: toggleActionTitle,
        style: .default,
        handler: { _ in
          tab.switchUserAgent()
        }
      )
    )

    UIImpactFeedbackGenerator(style: .heavy).vibrate()
    if UIDevice.current.userInterfaceIdiom == .pad {
      alert.popoverPresentationController?.sourceView = self.view
      alert.popoverPresentationController?.sourceRect = self.view.convert(
        button.frame,
        from: button.superview
      )
      alert.popoverPresentationController?.permittedArrowDirections = [.up]
    }
    present(alert, animated: true)
  }

  func topToolbarDidPressTabs(_ topToolbar: TopToolbarView) {
    showTabTray()
  }

  func topToolbarDidPressReaderMode(_ topToolbar: TopToolbarView) {
    tabManager.selectedTab?.readerMode?.toggleReaderMode()
  }

  func topToolbarDidPressPlaylistButton(_ urlBar: TopToolbarView) {
    guard let tab = tabManager.selectedTab, let playlistItem = tab.playlistItem else { return }
    switch tab.playlistItemState ?? .none {
    case .newItem:
      addToPlaylist(item: playlistItem) { [weak self] didAddItem in
        guard let self else { return }

        if didAddItem {
          self.updatePlaylistURLBar(tab: tab, state: .existingItem, item: playlistItem)

          DispatchQueue.main.async { [self] in
            let popover = self.createPlaylistPopover(item: playlistItem, tab: tab)
            popover.present(from: self.topToolbar.locationView.playlistButton, on: self)
          }
        }
      }
    case .existingItem:
      // Shows its own menu
      break
    case .none:
      break
    }
  }

  func topToolbarDidPressPlaylistMenuAction(
    _ urlBar: TopToolbarView,
    action: PlaylistURLBarButton.MenuAction
  ) {
    guard let tab = tabManager.selectedTab, let info = tab.playlistItem else { return }
    switch action {
    case .changeFolders:
      guard let item = PlaylistItem.getItem(uuid: info.tagId) else { return }
      let controller = PlaylistChangeFoldersViewController(item: item)
      self.present(controller, animated: true)
    case .openInPlaylist:
      DispatchQueue.main.async {
        self.openPlaylist(tab: tab, item: info)
      }
    case .remove:
      Task { @MainActor in
        if await PlaylistManager.shared.delete(item: info) {
          self.updatePlaylistURLBar(tab: tab, state: .newItem, item: info)
        }
      }
    case .undoRemove(let originalFolderUUID):
      addToPlaylist(item: info, folderUUID: originalFolderUUID)
    }
  }

  func topToolbarDisplayTextForURL(_ topToolbar: URL?) -> (String?, Bool) {
    // use the initial value for the URL so we can do proper pattern matching with search URLs
    let searchURL = self.tabManager.selectedTab?.currentInitialURL
    // Tor keeps its independent engine preference in both search architectures.
    if FeatureList.kUseChromiumSearchEngines.enabled && !privateBrowsingManager.isTorBrowsing {
      if let searchURL, let query = templateURLSearchTerms(from: searchURL) {
        return (query, true)
      }
      return (topToolbar?.absoluteString, false)
    }
    if let query = profile.searchEngines.queryForSearchURL(
      searchURL as URL?,
      forType: .init(
        isPrivate: privateBrowsingManager.isPrivateBrowsing,
        isTor: privateBrowsingManager.isTorBrowsing
      )
    ) {
      return (query, true)
    } else {
      return (topToolbar?.absoluteString, false)
    }
  }

  func topToolbarDidPressScrollToTop(_ topToolbar: TopToolbarView) {
    scrollSelectedTabToTop()
  }

  func scrollSelectedTabToTop() {
    guard searchContainer == nil,
      let scrollView = tabManager.selectedTab?.webViewProxy?.scrollView
    else { return }
    toolbarVisibilityViewModel.toolbarState = .expanded
    view.layoutIfNeeded()
    scrollView.setContentOffset(
      CGPoint(x: scrollView.contentOffset.x, y: -scrollView.adjustedContentInset.top),
      animated: true
    )
  }

  func topToolbarDidRequestSearchInput(
    _ topToolbar: TopToolbarView,
    initialText: String?,
    pasted: Bool,
    search: Bool
  ) {
    presentSearchInput(initialText: initialText, pasted: pasted, search: search)
  }

  func processAddressBar(
    text: String,
    isBraveSearchPromotion: Bool = false,
    isUserDefinedURLNavigation: Bool = false
  ) {
    recordURLBarSubmitLocationP3A(from: tabManager.selectedTab)
    processAddressBarTask?.cancel()
    processAddressBarTask = Task { @MainActor in
      if !isBraveSearchPromotion,
        await submitValidURL(text, isUserDefinedURLNavigation: isUserDefinedURLNavigation)
      {
        return
      } else {
        // We couldn't build a URL, so pass it on to the search engine.
        submitSearchText(text, isBraveSearchPromotion: isBraveSearchPromotion)

        if !privateBrowsingManager.isPrivateBrowsing {
          RecentSearch.addItem(type: .text, text: text, websiteUrl: nil)
        }
      }
    }
  }

  func topToolbarDidPressTranslateButton(_ urlBar: TopToolbarView) {
    guard let tab = tabManager.selectedTab else { return }

    if let translateTabHelper = tab.translate {
      translateTabHelper.toggleTranslation()
    }

    if let translateHelper = tab.legacyTranslateHelper {
      translateHelper.presentUI(on: self)

      if translateHelper.translationState == .active {
        translateHelper.revertTranslation()
      } else if translateHelper.translationState != .active {
        translateHelper.startTranslation(canShowToast: true)
      }
    }
  }

  func topToolbarIsShieldsEnabled(_ topToolbar: TopToolbarView, for url: URL?) -> Bool {
    guard let url, let currentTab = self.tabManager.selectedTab else { return false }
    return currentTab.braveShieldsHelper?.isBraveShieldsEnabled(for: url) ?? false
  }

  @MainActor private func submitValidURL(
    _ text: String,
    isUserDefinedURLNavigation: Bool
  ) async -> Bool {

    if let url = URL(string: text), url.scheme == "brave" || url.scheme == "chrome" {
      dismissSearchInput()
      finishEditingAndSubmit(url, isUserDefinedURLNavigation: isUserDefinedURLNavigation)
      return true
    }

    if tabManager.selectedTab?.isTor == true, let onionURL = TorDestination.onionURL(from: text) {
      finishEditingAndSubmit(onionURL, isUserDefinedURLNavigation: isUserDefinedURLNavigation)
      return true
    }

    guard let fixupURL = URIFixup.getURL(text) else {
      return false
    }
    if tabManager.selectedTab?.isTor == true {
      finishEditingAndSubmit(fixupURL, isUserDefinedURLNavigation: isUserDefinedURLNavigation)
      return true
    }

    // check text is decentralized DNS supported domain
    if let decentralizedDNSHelper = self.decentralizedDNSHelperFor(url: fixupURL) {
      dismissSearchInput()
      updateScreenTimeUrl(fixupURL)
      let result = await decentralizedDNSHelper.lookup(
        domain: fixupURL.schemelessAbsoluteDisplayString
      )
      guard !Task.isCancelled else { return true }  // user pressed stop, or typed new url
      switch result {
      case .loadInterstitial(let service):
        showWeb3ServiceInterstitialPage(service: service, originalURL: fixupURL)
        return true
      case .load(let resolvedURL):
        if resolvedURL.isIPFSScheme,
          let resolvedIPFSURL = IpfsAPI.resolveGatewayUrl(for: resolvedURL)
        {
          finishEditingAndSubmit(resolvedIPFSURL)
        } else {
          finishEditingAndSubmit(resolvedURL)
        }
        return true
      case .none:
        break
      }
    }

    // The user entered a URL, so use it.
    // Determine if url navigation is done from favourites or bookmarks
    // To handle bookmarklets properly
    finishEditingAndSubmit(fixupURL, isUserDefinedURLNavigation: isUserDefinedURLNavigation)
    return true
  }

  var isSearchContainerVisible: Bool {
    searchContainer?.parent == self
  }

  /// Presents the fullscreen search input over the browser. The toolbar and web view remain static.
  ///
  /// - Parameters:
  ///   - initialText: The text to seed the input field with (the current URL or search query).
  ///   - pasted: Whether the `initialText` was pasted (avoids highlighting the whole entry).
  ///   - search: Whether `initialText` should be treated as a search query.
  @MainActor
  func presentSearchInput(initialText: String?, pasted: Bool, search: Bool) {
    if let searchContainer {
      // Already editing - just seed the existing input (e.g. from a QR scan) and refocus.
      searchContainer.applyExternalQuery(initialText ?? "", search: search)
      searchContainer.inputBar.becomeFirstResponder()
      return
    }

    let isPrivate = tabManager.selectedTab?.isPrivate ?? false
    let tabProfile =
      tabManager.selectedTab?.profile
      ?? (isPrivate ? profileController.profile.offTheRecordProfile : profileController.profile)
    let container = SearchContainerViewController(
      tabManager: tabManager,
      bookmarkManager: bookmarkManager,
      historyAPI: profileController.historyAPI,
      autocompleteClassifier: AutocompleteClassifierFactory.get(profile: tabProfile),
      urlSanitizerService: URLSanitizerServiceFactory.get(profile: tabProfile),
      searchEngines: profile.searchEngines,
      tileSource: TopSitesTileSource(
        mostVisitedSites: privateBrowsingManager.isPrivateBrowsing ? nil : mostVisitedSites,
        isPrivateBrowsing: privateBrowsingManager.isPrivateBrowsing
      ),
      privateBrowsingManager: privateBrowsingManager,
      speechRecognizer: speechRecognizer,
      isAIChatAvailable: !isPrivate && Preferences.AIChat.leoInQuickSearchBarEnabled.value
        && AIChatUtils.isAIChatEnabled(for: profileController.profile.prefs),
      isPlaylistAvailable: profileController.profile.prefs.isPlaylistAvailable,
      searchDelegate: self,
      delegate: self,
      topSiteAction: { [weak self] action in
        self?.handleTopSiteAction(action: action)
      },
      recentSearchAction: { [weak self] recentSearch, shouldSubmitSearch in
        self?.handleRecentSearch(recentSearch, shouldSubmitSearch: shouldSubmitSearch)
      }
    )
    container.isUsingBottomBar = isUsingBottomBar
    self.searchContainer = container

    // Presented fullscreen above the toolbar so the toolbar and web view remain static, and so the
    // browser is never visible behind it (including with a hardware keyboard connected).
    addChild(container)
    view.addSubview(container.view)
    container.view.snp.makeConstraints {
      $0.edges.equalTo(view)
    }
    container.didMove(toParent: self)
    container.view.setNeedsLayout()
    container.view.layoutIfNeeded()

    container.view.alpha = 0
    UIViewPropertyAnimator.runningPropertyAnimator(withDuration: 0.1, delay: 0) {
      container.view.alpha = 1
    }

    webViewContainer.accessibilityElementsHidden = true
    UIAccessibility.post(notification: .screenChanged, argument: nil)

    // Pasted content is treated as a search query so suggestions appear immediately, and is not
    // selected (the cursor stays at the end).
    container.beginEditing(
      with: initialText,
      search: pasted ? true : search,
      selectAll: !pasted
    )
  }

  /// Dismisses the fullscreen search input and restores the browsing UI.
  func dismissSearchInput() {
    guard isSearchContainerVisible else { return }

    if let searchContainer {
      searchContainer.inputBar.resignFirstResponder()
      UIViewPropertyAnimator.runningPropertyAnimator(withDuration: 0.05, delay: 0) {
        searchContainer.view.alpha = 0
      } completion: { _ in
        searchContainer.willMove(toParent: nil)
        searchContainer.view.removeFromSuperview()
        searchContainer.removeFromParent()
      }
    }
    searchContainer = nil

    webViewContainer.accessibilityElementsHidden = false
    UIAccessibility.post(notification: .screenChanged, argument: nil)

    updateScreenTimeUrl(tabManager.selectedTab?.visibleURL)
    updateInContentHomePanel(tabManager.selectedTab?.visibleURL as URL?)
    updateTabsBarVisibility()
    topToolbar.updateViewsForToolbarChanges()
    activeNewTabPageViewController?.searchContainerDidDismiss()
  }

  // MARK: - SearchContainerViewControllerDelegate

  func searchContainer(_ container: SearchContainerViewController, didSubmitText text: String) {
    processAddressBar(text: text)
  }

  func searchContainerDidCancel(_ container: SearchContainerViewController) {
    dismissSearchInput()
  }

  func searchContainerDidTapPasteAndGo(_ container: SearchContainerViewController) {
    topToolbarDidPressPasteAndGoButton(topToolbar)
  }

  func searchContainerDidTapQRCode(_ container: SearchContainerViewController) {
    scanQRCode()
  }

  func searchContainerDidTapVoiceSearch(_ container: SearchContainerViewController) {
    topToolbarDidPressVoiceSearchButton(topToolbar)
  }

  func topToolbarDidBeginDragInteraction(_ topToolbar: TopToolbarView) {
  }

  func topToolbarDidTapBraveShieldsButton(_ topToolbar: TopToolbarView) {
    presentBraveShieldsView()
  }

  func presentBraveShieldsView() {
    guard let selectedTab = tabManager.selectedTab, var url = selectedTab.lastCommittedURL else {
      return
    }
    if let internalURL = InternalURL(url) {
      guard let orignalURL = internalURL.url.strippedInternalURL else { return }
      url = orignalURL
    }
    if !url.isWebPage(includeDataURIs: false) {
      return
    }

    weak var weakShieldsPanelVC: UIViewController?
    weak var weakShieldsPanelViewModel: ShieldsPanelViewModel?
    let shieldsPanelActionHandler: (ShieldsPanelAction) -> Void = {
      [weak self, weak selectedTab] action in
      guard let self, let selectedTab else { return }
      switch action {
      case .navigate(let target, let dismiss):
        if dismiss {
          weakShieldsPanelVC?.dismiss(animated: true) {
            self.navigate(to: target, tab: selectedTab, url: url, on: nil)
          }
        } else {
          self.navigate(to: target, tab: selectedTab, url: url, on: weakShieldsPanelVC)
        }
      case .changedShieldSettings:
        self.changedShieldSettings()
      case .shredSiteData:
        weakShieldsPanelVC?.dismiss(animated: true) {
          self.shredData(for: url, in: selectedTab)
        }
      case .blockElement:
        weakShieldsPanelVC?.dismiss(animated: true) {
          selectedTab.elementPickerTabHelper?.showPicker()
        }
      case .clearBlockedElements:
        Task {
          weakShieldsPanelViewModel?.isClearingBlockedElements = true
          defer {
            weakShieldsPanelViewModel?.isClearingBlockedElements = false
          }
          let storage = CustomFilterListStorage.shared
          do {
            try await storage.clearBlockedElements(for: url)
          } catch {
            Logger.module.error("Failed to clear blocked elements: \(error.localizedDescription)")
          }
          weakShieldsPanelViewModel?.hasBlockedElements = await storage.hasBlockedElements(for: url)
          weakShieldsPanelVC?.dismiss(animated: true)
          selectedTab.reload()
        }
      case .openURLInNewTab(let url):
        weakShieldsPanelVC?.dismiss(animated: true) {
          self.tabManager.addTabAndSelect(
            URLRequest(url: url),
            afterTab: selectedTab,
            isPrivate: selectedTab.isPrivate
          )
        }
      }
    }
    if FeatureList.kShowUpdatedShieldsPanel.enabled {
      let viewModel = ShieldsPanelViewModel(
        tab: selectedTab,
        stats: selectedTab.contentBlocker?.$stats.eraseToAnyPublisher()
          ?? Just(.init()).eraseToAnyPublisher(),
        blockedRequests: selectedTab.contentBlocker?.$blockedRequests.map(Array.init)
          .eraseToAnyPublisher() ?? Just([]).eraseToAnyPublisher(),
        isShredEnabled: FeatureList.kBraveShredFeature.enabled
      )
      weakShieldsPanelViewModel = viewModel
      Task { [weak viewModel] in
        let hasBlockedElements = await CustomFilterListStorage.shared.hasBlockedElements(for: url)
        viewModel?.hasBlockedElements = hasBlockedElements
      }
      let shieldsPanelViewController = ShieldsPanelViewController(
        url: url,
        viewModel: viewModel,
        action: shieldsPanelActionHandler
      )
      weakShieldsPanelVC = shieldsPanelViewController
      if UIDevice.current.userInterfaceIdiom == .pad {
        shieldsPanelViewController.modalPresentationStyle = .popover
      }
      shieldsPanelViewController.popoverPresentationController?.sourceView =
        topToolbar.shieldsButton
      shieldsPanelViewController.popoverPresentationController?.sourceRect =
        topToolbar.shieldsButton.bounds
      shieldsPanelViewController.popoverPresentationController?.popoverLayoutMargins = .init(
        equalInset: 4
      )
      shieldsPanelViewController.popoverPresentationController?.permittedArrowDirections = [
        .up, .down,
      ]
      self.present(shieldsPanelViewController, animated: true)
    } else {
      let popover = PopoverController(
        contentController: PopoverNavigationController(
          rootViewController: LegacyShieldsPanelViewController(
            url: url,
            tab: selectedTab,
            callback: shieldsPanelActionHandler
          )
        ),
        contentSizeBehavior: .preferredContentSize
      )
      weakShieldsPanelVC = popover
      popover.present(from: topToolbar.shieldsButton, on: self)
    }
  }

  private func navigate(
    to target: ShieldsPanelAction.NavigationTarget,
    tab: some TabState,
    url: URL,
    on viewController: UIViewController?
  ) {
    let presentingViewController = viewController ?? self
    switch target {
    case .shareStats:
      let activityController =
        ShieldsActivityItemSourceProvider.shared.setupGlobalShieldsActivityController(
          isPrivateBrowsing: tab.isPrivate,
          shieldStats: shieldStats
        )
      activityController.popoverPresentationController?.sourceView = topToolbar.shieldsButton
      presentingViewController.present(activityController, animated: true, completion: nil)
    case .globalShields:
      showGlobalShieldsSettings()
    case .reportBrokenSite:
      if let internalURL = InternalURL(url), let displayURL = internalURL.displayURL {
        showSubmitReportView(for: displayURL)
      } else {
        showSubmitReportView(for: url)
      }
    }
  }

  private func changedShieldSettings() {
    let currentDomain = self.tabManager.selectedTab?.visibleURL?.baseDomain
    let browsers = UIApplication.shared.connectedScenes.compactMap({ $0 as? UIWindowScene })
      .compactMap({ $0.browserViewController })

    browsers.forEach { browser in
      // Update the shields status immediately
      browser.topToolbar.refreshShieldsStatus()

      // Reload the tabs. This will also trigger an update of the brave icon in `TabLocationView` if
      // the setting changed is the global `.AllOff` shield
      browser.tabManager.allTabs.forEach {
        if $0.visibleURL?.baseDomain == currentDomain {
          $0.reload()
          // Domain specific shield setting changed, reset selectors cache.
          $0.cosmeticFilteringTabHelper?.resetSelectorsCache()
        }
      }
    }
  }

  private func showGlobalShieldsSettings() {
    weak var spinner: SpinnerView?
    let profile = profileController.profile
    let controller = UIHostingController(
      rootView: AdvancedShieldsSettingsView(
        settings: AdvancedShieldsSettings(
          profile: profile,
          tabManager: self.tabManager,
          feedDataSource: self.feedDataSource,
          debounceService: DebounceServiceFactory.get(profile: profile),
          braveShieldsSettings: BraveShieldsSettingsServiceFactory.get(profile: profile),
          httpsUpgradeService: HttpsUpgradeServiceFactory.get(profile: profile),
          historyAPI: profileController.historyAPI,
          serpMetrics: SerpMetricsServiceFactory.get(profile: profile),
          prefs: profile.prefs,
          p3aUtils: braveCore.p3aUtils,
          localState: braveCore.localState,
          rewards: rewards,
          braveStats: profileController.braveStats,
          webcompatReporterHandler: WebcompatReporter.ServiceFactory.get(profile: profile),
          clearDataCallback: { [weak self] isLoading, isHistoryCleared in
            guard let self else { return }
            guard let view = self.navigationController?.view, view.window != nil else {
              assertionFailure()
              return
            }

            if isLoading, spinner == nil {
              let newSpinner = SpinnerView()
              newSpinner.present(on: view)
              spinner = newSpinner
            } else {
              spinner?.dismiss()
              spinner = nil
            }

            if isHistoryCleared {
              // Donate Clear Browser History for suggestions
              let clearBrowserHistoryActivity = ActivityShortcutManager.shared
                .createShortcutActivity(type: .clearBrowsingHistory)
              self.userActivity = clearBrowserHistoryActivity
              clearBrowserHistoryActivity.becomeCurrent()
            }
          }
        )
      )
    )

    controller.rootView.openURLAction = { [unowned self] url in
      openDestinationURL(url)
    }

    let container = SettingsNavigationController(rootViewController: controller)
    container.modalPresentationStyle =
      UIDevice.current.userInterfaceIdiom == .phone ? .pageSheet : .formSheet
    controller.navigationItem.rightBarButtonItem = .doneButton(
      target: container,
      action: #selector(SettingsNavigationController.done)
    )
    self.present(container, animated: true)
  }

  func showCustomFilterListEditor() {
    let controller = UIHostingController(rootView: CustomFilterListEditor())
    controller.modalPresentationStyle =
      UIDevice.current.userInterfaceIdiom == .phone ? .pageSheet : .formSheet
    present(controller, animated: true)
  }

  func shredData(for url: URL, in tab: some TabState) {
    LottieAnimationView.showShredAnimation(on: view) {
      self.tabManager.shredData(for: url, in: tab)
    }
  }

  func showSubmitReportView(for url: URL) {
    // Strip fragments and query params from url
    var components = URLComponents(url: url, resolvingAgainstBaseURL: false)
    components?.fragment = nil
    components?.queryItems = nil
    guard let cleanedURL = components?.url,
      let selectedTab = tabManager.selectedTab,
      let webcompatReporter = WebcompatReporter.ServiceFactory.get(
        profile: selectedTab.profile
      )
    else { return }

    let viewController = UIHostingController(
      rootView: SubmitReportView(
        url: cleanedURL,
        webcompatReporter: webcompatReporter,
        tab: selectedTab
      )
    )

    viewController.modalPresentationStyle = .popover
    viewController.preferredContentSize = CGSize(width: 400, height: 600)

    if let popover = viewController.popoverPresentationController {
      popover.sourceView = topToolbar.shieldsButton
      popover.sourceRect = topToolbar.shieldsButton.bounds

      let sheet = popover.adaptiveSheetPresentationController
      sheet.largestUndimmedDetentIdentifier = .medium
      sheet.prefersEdgeAttachedInCompactHeight = true
      sheet.widthFollowsPreferredContentSizeWhenEdgeAttached = true
      sheet.prefersGrabberVisible = true
    }
    navigationController?.present(viewController, animated: true)
  }

  // TODO: This logic should be fully abstracted away and share logic from current MenuViewController
  // See: https://github.com/brave/brave-ios/issues/1452
  func topToolbarDidTapShortcutButton(_ topToolbar: TopToolbarView) {
    guard
      let shortcut = Preferences.General.toolbarShortcutButton.value.flatMap(WidgetShortcut.init)
    else {
      return
    }
    NavigationPath.handleWidgetShortcut(shortcut, with: self)
  }

  func topToolbarAvailableShortcutButtons(
    _ topToolbar: TopToolbarView
  ) -> OrderedSet<WidgetShortcut> {
    return WidgetShortcut.eligibleButtonShortcuts(
      prefs: profileController.profile.prefs,
      isWalletAvailable: profileController.braveWalletAPI.isAllowed
    )
  }

  func topToolbarDidTapBraveRewardsButton(_ topToolbar: TopToolbarView) {
    showBraveRewardsPanel()
  }

  func topToolbarDidTapMenuButton(_ topToolbar: TopToolbarView) {
    tabToolbarDidPressMenu(topToolbar)
  }

  func topToolbarDidPressQrCodeButton(_ urlBar: TopToolbarView) {
    scanQRCode()
  }

  func topToolbarDidPressVoiceSearchButton(_ urlBar: TopToolbarView) {
    guard tabManager.selectedTab?.isTor != true else { return }
    Task { @MainActor [self] in
      onPendingRequestUpdatedCancellable = speechRecognizer.$finalizedRecognition.sink {
        [weak self] finalizedRecognition in
        guard let self else { return }

        if let finalizedRecognition {
          // Feedback indicating recognition is finalized
          AudioServicesPlayAlertSound(SystemSoundID(kSystemSoundID_Vibrate))
          UIImpactFeedbackGenerator(style: .medium).vibrate()
          stopVoiceSearch(searchQuery: finalizedRecognition)
        }
      }

      let permissionStatus = await SpeechRecognizer.requestPermission()

      if permissionStatus {
        openVoiceSearch(speechRecognizer: speechRecognizer)
      } else {
        showNoMicrophoneWarning()
      }
    }

    func openVoiceSearch(speechRecognizer: SpeechRecognizer) {
      // Pause active playing in PiP when Audio Search is enabled
      if PlaylistCoordinator.shared.isPictureInPictureActive {
        PlaylistCoordinator.shared.pauseAllPlayback()
      }

      voiceSearchViewController = PopupViewController(
        rootView: SpeechToTextInputView(
          speechModel: speechRecognizer,
          disclaimer: Strings.VoiceSearch.screenDisclaimer
        )
      )

      if let voiceSearchController = voiceSearchViewController {
        voiceSearchController.modalTransitionStyle = .crossDissolve
        voiceSearchController.modalPresentationStyle = .overFullScreen
        present(voiceSearchController, animated: true)
      }
    }

    func showNoMicrophoneWarning() {
      let alertController = UIAlertController(
        title: Strings.VoiceSearch.microphoneAccessRequiredWarningTitle,
        message: Strings.VoiceSearch.microphoneAccessRequiredWarningDescription,
        preferredStyle: .alert
      )

      let settingsAction = UIAlertAction(
        title: Strings.settings,
        style: .default
      ) { _ in
        let url = URL(string: UIApplication.openSettingsURLString)!
        UIApplication.shared.open(url, options: [:], completionHandler: nil)
      }

      let cancelAction = UIAlertAction(title: Strings.CancelString, style: .cancel, handler: nil)

      alertController.addAction(settingsAction)
      alertController.addAction(cancelAction)

      present(alertController, animated: true)
    }
  }

  func topToolbarDidPressPasteAndGoButton(_ urlBar: TopToolbarView) {
    if UIPasteboard.general.hasStrings || UIPasteboard.general.hasURLs,
      let searchQuery = UIPasteboard.general.string
        ?? UIPasteboard.general.url?.absoluteString
    {
      if let fixupURL = URIFixup.getURL(searchQuery) {
        finishEditingAndSubmit(fixupURL)
        return
      }

      self.submitSearchText(searchQuery)
    }
  }

  func stopVoiceSearch(searchQuery: String? = nil) {
    voiceSearchViewController?.dismiss(animated: true) {
      if let query = searchQuery {
        self.submitSearchText(query)
      }

      self.speechRecognizer.clearSearch()
    }
  }

  func topToolbarDidTapWalletButton(_ urlBar: TopToolbarView) {
    guard let selectedTab = tabManager.selectedTab,
      let tabDappStore = selectedTab.wallet?.tabDappStore,
      let origin = selectedTab.lastCommittedURL?.origin
    else {
      return
    }
    // System components sit on top so we want to dismiss it
    selectedTab.dismissFindInteraction()
    presentWalletPanel(from: origin, with: tabDappStore)
  }

  /// Handles selection of a recent search in the favorites screen: seeds the input field and, when
  /// requested, navigates. Passed to the search container as its favorites `recentSearchAction`.
  private func handleRecentSearch(_ recentSearch: RecentSearch?, shouldSubmitSearch: Bool) {
    let submitSearch = { [weak self] (text: String) in
      if let fixupURL = URIFixup.getURL(text) {
        self?.finishEditingAndSubmit(fixupURL)
        return
      }

      self?.submitSearchText(text)
    }

    guard let recentSearch = recentSearch,
      let searchType = RecentSearchType(rawValue: recentSearch.searchType)
    else { return }

    if shouldSubmitSearch {
      recentSearch.update(dateAdded: Date())
    }

    switch searchType {
    case .text:
      if let text = recentSearch.text {
        searchContainer?.applyExternalQuery(text, search: true)

        if shouldSubmitSearch {
          submitSearch(text)
        }
      }
    case .website:
      if let text = recentSearch.text {
        searchContainer?.applyExternalQuery(text, search: true)

        if shouldSubmitSearch {
          if let urlString = recentSearch.websiteUrl,
            let url = URL(string: urlString)
          {
            finishEditingAndSubmit(url)
          } else {
            submitSearch(text)
          }
        }
      }
    case .qrCode:
      if let text = recentSearch.text {
        searchContainer?.applyExternalQuery(text, search: true)

        if shouldSubmitSearch {
          submitSearch(text)
        }
      } else if let websiteUrl = recentSearch.websiteUrl {
        searchContainer?.applyExternalQuery(websiteUrl, search: true)

        if shouldSubmitSearch {
          submitSearch(websiteUrl)
        }
      }
    }
  }

  func openAddBookmark() {
    guard let selectedTab = tabManager.selectedTab,
      let selectedUrl = selectedTab.visibleURL,
      !(selectedUrl.isLocal || selectedUrl.isInternalURL(for: .readermode))
    else {
      return
    }

    let bookmarkUrl = selectedUrl.decodeEmbeddedInternalURL(for: .readermode) ?? selectedUrl

    let mode = BookmarkEditMode.addBookmark(
      title: selectedTab.displayTitle,
      url: bookmarkUrl.absoluteString
    )

    let addBookMarkController = AddEditBookmarkTableViewController(
      bookmarkManager: bookmarkManager,
      mode: mode,
      isPrivateBrowsing: privateBrowsingManager.isPrivateBrowsing
    )
    presentSettingsNavigation(with: addBookMarkController, cancelEnabled: true)
  }

  func presentSettingsNavigation(with controller: UIViewController, cancelEnabled: Bool = false) {
    let navigationController = SettingsNavigationController(rootViewController: controller)
    navigationController.modalPresentationStyle = .formSheet

    let cancelBarbutton = UIBarButtonItem(
      barButtonSystemItem: .cancel,
      target: navigationController,
      action: #selector(SettingsNavigationController.done)
    )

    let doneBarbutton = UIBarButtonItem.doneButton(
      target: navigationController,
      action: #selector(SettingsNavigationController.done)
    )
    navigationController.navigationBar.topItem?.leftBarButtonItem =
      cancelEnabled ? cancelBarbutton : nil

    navigationController.navigationBar.topItem?.rightBarButtonItem = doneBarbutton

    present(navigationController, animated: true)
  }

  func presentMenu(from tabToolbar: ToolbarProtocol) {
    if tabManager.selectedTab?.isTor == true {
      presentTorMenu(from: tabToolbar.menuButton)
      return
    }
    /// The selected tab's url, or the extracted url from
    /// error page or reader mode page
    let selectedTabURL: URL? = {
      guard let url = tabManager.selectedTab?.visibleURL else { return nil }

      if let internalURL = InternalURL(url) {
        if internalURL.isReaderModePage {
          return internalURL.extractedUrlParam
        }
        return nil
      }
      if url.isNewTabURL {
        return nil
      }
      return url
    }()

    clearPageZoomDialog()

    var activities: [UIActivity] = []
    if let url = selectedTabURL, let tab = tabManager.selectedTab {
      activities = makeShareActivities(
        url: url,
        tab: tab,
        syncAPI: profileController.syncAPI,
        sendTabAPI: profileController.sendTabAPI,
        feedDataSource: feedDataSource,
        isBraveNewsAvailable: profileController.profile.prefs.isBraveNewsAvailable,
        source: .init(
          view: view,
          rect: view.convert(
            topToolbar.menuButton.frame,
            from: topToolbar.menuButton.superview
          ),
          arrowDirection: .up
        ),
        callbacks: .init(
          onToggleReaderMode: { tab.readerMode?.toggleReaderMode() },
          onDisplayPageZoom: { [weak self] in self?.displayPageZoomDialog() },
          onAddSearchEngine: { [weak self] in
            guard let self else { return }
            self.evaluateWebsiteSupportOpenSearchEngine(in: tab)
            self.addCustomSearchEngineForFocusedElement()
          },
          onDisplayCertificate: { [weak self] in self?.displayPageCertificateInfo() },
          onShowSubmitReport: { [weak self] url in self?.showSubmitReportView(for: url) },
          onCleanUp: { [weak self] in self?.showQueuedAlertIfAvailable() }
        )
      )
    }

    presentBrowserMenu(
      from: tabToolbar.menuButton,
      activities: activities,
      tab: tabManager.selectedTab,
      pageURL: selectedTabURL
    )
  }
}

extension BrowserViewController: ToolbarDelegate {
  func tabToolbarDidPressSearch(_ tabToolbar: ToolbarProtocol, button: UIButton) {
    topToolbar.tabLocationViewDidTapLocation(topToolbar.locationView)
  }

  func tabToolbarDidSelectNewTab(_ tabToolbar: ToolbarProtocol, isPrivate: Bool) {
    let openNewTab = { [weak self] in
      self?.openBlankNewTab(
        attemptLocationFieldFocus: Preferences.General.openKeyboardOnNTPSelection.value,
        isPrivate: isPrivate
      )
    }
    if isPrivate, !privateBrowsingManager.isPrivateBrowsing,
      Preferences.Privacy.privateBrowsingLock.value
    {
      askForLocalAuthentication { success, error in
        if success {
          openNewTab()
        }
      }
    } else {
      openNewTab()
    }
  }

  func tabToolbarDidSelectNewWindow(_ tabToolbar: ToolbarProtocol, isPrivate: Bool) {
    openInNewWindow(url: nil, isPrivate: isPrivate)
  }

  func tabToolbarDidSelectBookmarkTab(_ tabToolbar: ToolbarProtocol) {
    openAddBookmark()
  }

  func tabToolbarDidSelectBookmarkAllTabs(_ tabToolbar: ToolbarProtocol) {
    let mode = BookmarkEditMode.addFolderUsingTabs(
      title: Strings.savedTabsFolderTitle,
      tabList: tabManager.tabsForCurrentMode
    )
    let addBookMarkController = AddEditBookmarkTableViewController(
      bookmarkManager: bookmarkManager,
      mode: mode,
      isPrivateBrowsing: privateBrowsingManager.isPrivateBrowsing
    )
    presentSettingsNavigation(with: addBookMarkController, cancelEnabled: true)
  }

  func tabToolbarDidSelectDuplicateTab(_ tabToolbar: ToolbarProtocol) {
    guard let selectedTab = tabManager.selectedTab, let url = selectedTab.visibleURL else {
      return
    }
    tabManager.addTabAndSelect(
      URLRequest(url: url),
      afterTab: selectedTab,
      isPrivate: selectedTab.isPrivate
    )
  }

  func tabToolbarDidSelectViewRecentlyClosedTabs(_ tabToolbar: ToolbarProtocol) {
    if privateBrowsingManager.isPrivateBrowsing {
      return
    }
    var recentlyClosedTabsView = RecentlyClosedTabsView(tabManager: tabManager)
    recentlyClosedTabsView.onRecentlyClosedSelected = { [weak self] recentlyClosed in
      self?.tabManager.addAndSelectRecentlyClosed(recentlyClosed)

      // After opening the Recently Closed in a new tab delete it from list
      RecentlyClosed.remove(with: recentlyClosed.url)
    }
    present(UIHostingController(rootView: recentlyClosedTabsView), animated: true)
  }

  func tabToolbarDidSelectReopenRecentlyClosedTab(_ tabToolbar: ToolbarProtocol) {
    if privateBrowsingManager.isPrivateBrowsing {
      return
    }
    guard let recentlyClosedTab = RecentlyClosed.first() else { return }
    tabManager.addAndSelectRecentlyClosed(recentlyClosedTab)
    RecentlyClosed.remove(with: recentlyClosedTab.url)
  }

  func tabToolbarDidSelectCloseTab(_ tabToolbar: ToolbarProtocol) {
    guard let tab = tabManager.selectedTab else { return }
    if tab.readerMode?.state == .active {
      hideReaderModeBar(animated: false)
    }
    // Add the tab information to recently closed before removing
    tabManager.addTabToRecentlyClosed(tab)
    tabManager.removeTab(tab)
  }

  func tabToolbarDidSelectShredSiteData(_ tabToolbar: ToolbarProtocol) {
    guard let tab = tabManager.selectedTab, let url = tab.lastCommittedURL else { return }
    let alert = UIAlertController.shredDataAlert(url: url) { [weak self] _ in
      self?.shredData(for: url, in: tab)
    }
    present(alert, animated: true)
  }

  func tabToolbarDidSelectCloseOtherTabs(_ tabToolbar: ToolbarProtocol) {
    showCloseTabsWarning(isActiveTabIncluded: false, from: tabToolbar.tabsButton)
  }

  func tabToolbarDidSelectCloseAllTabs(_ tabToolbar: ToolbarProtocol) {
    showCloseTabsWarning(isActiveTabIncluded: true, from: tabToolbar.tabsButton)
  }

  func tabToolbarDidPressBack(_ tabToolbar: ToolbarProtocol, button: UIButton) {
    tabManager.selectedTab?.goBack()
    tabManager.selectedTab?.externalAppURLHelper?.reset()
    recordNavigationActionP3A(isNavigationActionForward: false)
  }

  func tabToolbarDidLongPressBack(_ tabToolbar: ToolbarProtocol, button: UIButton) {
    UIImpactFeedbackGenerator(style: .heavy).vibrate()
    showBackForwardList()
  }

  func tabToolbarDidPressForward(_ tabToolbar: ToolbarProtocol, button: UIButton) {
    tabManager.selectedTab?.goForward()
    tabManager.selectedTab?.externalAppURLHelper?.reset()
    recordNavigationActionP3A(isNavigationActionForward: true)
  }

  func tabToolbarDidPressShare() {
    if let tab = tabManager.selectedTab, tab.isTor, let url = tab.visibleURL {
      presentActivityViewController(
        url, tab: tab,
        source: .init(view: toolbar?.menuButton ?? topToolbar.menuButton,
                      rect: (toolbar?.menuButton ?? topToolbar.menuButton).bounds,
                      arrowDirection: [.up, .down])
      )
      return
    }
    navigationHelper.openShareSheet()
  }

  func tabToolbarDidPressMenu(_ tabToolbar: ToolbarProtocol) {
    presentMenu(from: tabToolbar)
  }

  func tabToolbarDidPressAddTab(_ tabToolbar: ToolbarProtocol, button: UIButton) {
    recordCreateTabAction(location: .toolbar)
    self.openBlankNewTab(
      attemptLocationFieldFocus: Preferences.General.openKeyboardOnNTPSelection.value,
      isPrivate: privateBrowsingManager.isPrivateBrowsing
    )
  }

  func tabToolbarDidLongPressForward(_ tabToolbar: ToolbarProtocol, button: UIButton) {
    UIImpactFeedbackGenerator(style: .heavy).vibrate()
    showBackForwardList()
  }

  func tabToolbarDidPressTabs(_ tabToolbar: ToolbarProtocol, button: UIButton) {
    showTabTray()
  }

  func topToolbarDidTapSecureContentState(_ urlBar: TopToolbarView) {
    guard let tab = tabManager.selectedTab, let url = tab.visibleURL
    else { return }
    let hasCertificate = tab.serverTrust != nil
    let pageSecurityView = PageSecurityView(
      displayURL: urlBar.locationView.urlDisplayLabel.text ?? url.absoluteDisplayString,
      secureState: tab.visibleSecureContentState,
      hasCertificate: hasCertificate,
      presentCertificateViewer: { [weak self] in
        self?.dismiss(animated: true)
        self?.displayPageCertificateInfo()
      }
    )
    let popoverController = PopoverController(content: pageSecurityView)
    popoverController.present(from: urlBar.locationView.secureContentStateButton, on: self)
  }

  private func showCloseTabsWarning(isActiveTabIncluded: Bool, from sourceView: UIView) {
    let alert = UIAlertController(
      title: nil,
      message: isActiveTabIncluded ? Strings.closeAllTabsPrompt : Strings.closeAllOtherTabsPrompt,
      preferredStyle: .actionSheet
    )
    let cancelAction = UIAlertAction(title: Strings.CancelString, style: .cancel)
    let closedTabsTitle =
      isActiveTabIncluded
      ? String(format: Strings.closeAllTabsTitle, tabManager.tabsForCurrentMode.count)
      : Strings.closeAllOtherTabsTitle
    let closeAllAction = UIAlertAction(title: closedTabsTitle, style: .destructive) {
      [weak self] _ in
      guard let self else { return }
      if !self.privateBrowsingManager.isPrivateBrowsing {
        // Add the tab information to recently closed before removing
        self.tabManager.addAllTabsToRecentlyClosed(isActiveTabIncluded: isActiveTabIncluded)
      }
      self.tabManager.removeAllForCurrentMode(isActiveTabIncluded: isActiveTabIncluded)
    }
    alert.addAction(closeAllAction)
    alert.addAction(cancelAction)

    if let popoverPresentation = alert.popoverPresentationController {
      popoverPresentation.sourceView = sourceView
      popoverPresentation.sourceRect =
        .init(x: sourceView.frame.width / 2, y: sourceView.frame.height, width: 1, height: 1)
    }

    present(alert, animated: true)
  }

  func showBackForwardList() {
    if let backForwardList = tabManager.selectedTab?.backForwardList {
      let backForwardViewController = BackForwardListViewController(
        profile: profile,
        backForwardList: backForwardList
      )
      backForwardViewController.tabManager = tabManager
      backForwardViewController.bvc = self
      backForwardViewController.modalPresentationStyle = .overCurrentContext
      backForwardViewController.backForwardTransitionDelegate = BackForwardListAnimator()
      backForwardViewController.toolbarUrlActionsDelegate = self
      self.present(backForwardViewController, animated: true, completion: nil)
    }
  }

  func tabToolbarDidSwipeToChangeTabs(
    _ tabToolbar: ToolbarProtocol,
    direction: UISwipeGestureRecognizer.Direction
  ) {
    if !Preferences.General.toolbarGesturesEnabled.value { return }
    let tabs = tabManager.tabsForCurrentMode
    guard let selectedTab = tabManager.selectedTab,
      let index = tabs.firstIndex(where: { $0 === selectedTab })
    else { return }
    let newTabIndex = index + (direction == .left ? -1 : 1)
    if newTabIndex >= 0 && newTabIndex < tabs.count {
      tabManager.selectTab(tabs[newTabIndex])
    }
  }

  func stopTabToolbarLoading() {
    tabManager.selectedTab?.stopLoading()
    processAddressBarTask?.cancel()
    topToolbarDidPressReloadTask?.cancel()
  }
}

extension BrowserViewController: UIContextMenuInteractionDelegate {
  public func contextMenuInteraction(
    _ interaction: UIContextMenuInteraction,
    configurationForMenuAtLocation location: CGPoint
  ) -> UIContextMenuConfiguration? {
    let configuration = UIContextMenuConfiguration(identifier: nil, previewProvider: nil) {
      [unowned self] _ in
      let actionMenus: [UIMenu?] = [
        makePasteMenu(), makeCopyMenu(), makeReloadMenu(),
      ]

      return UIMenu(children: actionMenus.compactMap({ $0 }))
    }
    configuration.preferredMenuElementOrder = .priority
    return configuration
  }

  /// Create the "Request Destop Site" / "Request Mobile Site" menu if the tab has a webpage loaded
  private func makeReloadMenu() -> UIMenu? {
    guard let tab = tabManager.selectedTab, let url = tab.visibleURL, url.isWebPage() else {
      return nil
    }
    let reloadTitle =
      tab.currentUserAgentType == .desktop
      ? Strings.appMenuViewMobileSiteTitleString : Strings.appMenuViewDesktopSiteTitleString
    let reloadIcon = tab.currentUserAgentType == .desktop ? "leo.smartphone" : "leo.monitor"
    let reloadAction = UIAction(
      title: reloadTitle,
      image: UIImage(braveSystemNamed: reloadIcon),
      handler: UIAction.deferredActionHandler { [weak tab] _ in
        tab?.switchUserAgent()
      }
    )

    return UIMenu(options: .displayInline, children: [reloadAction])
  }

  /// Create the "Paste"  and "Paste and Go" menu if there is anything on the `UIPasteboard`
  private func makePasteMenu() -> UIMenu? {
    guard UIPasteboard.general.hasStrings || UIPasteboard.general.hasURLs else { return nil }

    let children: [UIAction] = [
      UIAction(
        identifier: .pasteAndGo,
        handler: UIAction.deferredActionHandler { _ in
          if let pasteboardContents = UIPasteboard.general.string {
            self.processAddressBar(text: pasteboardContents)
          }
        }
      ),
      UIAction(
        identifier: .paste,
        handler: UIAction.deferredActionHandler { _ in
          if let pasteboardContents = UIPasteboard.general.string {
            self.presentSearchInput(initialText: pasteboardContents, pasted: true, search: true)
          }
        }
      ),
    ]

    return UIMenu(options: .displayInline, children: children)
  }

  /// Create the "Copy Link" and "Copy Clean Link" menu if there is any URL loaded on the tab.
  ///
  /// - Note: "Copy Clean Link" will be included even if no cleaning is done to the url.
  private func makeCopyMenu() -> UIMenu? {
    let tab = tabManager.selectedTab
    guard let url = tab?.visibleURL?.displayURL else { return nil }

    var children: [UIAction] = [
      UIAction(
        title: Strings.copyLinkActionTitle,
        image: UIImage(braveSystemNamed: "leo.copy"),
        handler: UIAction.deferredActionHandler { _ in
          UIPasteboard.general.url = url as URL
        }
      )
    ]

    if let tab, let service = URLSanitizerServiceFactory.get(profile: tab.profile) {
      children.append(
        UIAction(
          title: Strings.copyCleanLink,
          image: UIImage(braveSystemNamed: "leo.copy.clean"),
          handler: UIAction.deferredActionHandler { _ in
            let cleanedURL = service.sanitize(url: url) ?? url
            UIPasteboard.general.url = cleanedURL
          }
        )
      )
    }

    return UIMenu(options: .displayInline, children: children)
  }
}

// MARK: UINavigationControllerDelegate

extension BrowserViewController: UINavigationControllerDelegate {
  public func navigationControllerSupportedInterfaceOrientations(
    _ navigationController: UINavigationController
  ) -> UIInterfaceOrientationMask {
    return navigationController.visibleViewController?.supportedInterfaceOrientations
      ?? navigationController.supportedInterfaceOrientations
  }

  public func navigationControllerPreferredInterfaceOrientationForPresentation(
    _ navigationController: UINavigationController
  ) -> UIInterfaceOrientation {
    return navigationController.visibleViewController?.preferredInterfaceOrientationForPresentation
      ?? navigationController.preferredInterfaceOrientationForPresentation
  }
}
