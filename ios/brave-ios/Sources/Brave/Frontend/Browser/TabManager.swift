// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShields
import BraveWallet
import CoreData
import Data
import Favicon
import Foundation
import Growth
import Preferences
import Shared
@_spi(ChromiumWebViewAccess) import Web
import WebKit
import os.log

protocol TabManagerDelegate: AnyObject {
  func tabManager(
    _ tabManager: TabManager,
    didSelectedTabChange selected: (any TabState)?,
    previous: (any TabState)?
  )
  func tabManager(_ tabManager: TabManager, willAddTab tab: some TabState)
  func tabManager(_ tabManager: TabManager, didAddTab tab: some TabState)
  func tabManager(_ tabManager: TabManager, willRemoveTab tab: some TabState)
  func tabManager(_ tabManager: TabManager, didRemoveTab tab: some TabState)

  func tabManagerDidRestoreTabs(_ tabManager: TabManager)
  func tabManagerDidAddTabs(_ tabManager: TabManager)
  func tabManagerDidRemoveAllTabs(_ tabManager: TabManager, toast: ButtonToast?)
  /// Called when a group is created, renamed, recolored or dissolved, or when tabs join or leave
  /// a group.
  /// Not called when a group disappears because its last tab was closed, `didRemoveTab` covers that.
  func tabManagerDidChangeTabGroups(_ tabManager: TabManager)
}

protocol TabManagerStateDelegate: AnyObject {
  func tabManagerWillStoreTabs(_ tabs: [any TabState])
}

// We can't use a WeakList here because this is a protocol.
class WeakTabManagerDelegate {
  weak var value: TabManagerDelegate?

  init(value: TabManagerDelegate) {
    self.value = value
  }

  func get() -> TabManagerDelegate? {
    return value
  }
}

// TabManager must extend NSObjectProtocol in order to implement WKNavigationDelegate
class TabManager: NSObject {
  fileprivate var delegates = [WeakTabManagerDelegate]()
  weak var stateDelegate: TabManagerStateDelegate?

  /// Internal url to access the new tab page.
  static let ntpInteralURL = URL(string: "about://newtab")!

  /// When a URL is invalid and can't be restored or loaded, we display about:blank#blocked (same as on Desktop)
  static let aboutBlankBlockedURL = URL(string: "about:blank")!

  func addDelegate(_ delegate: TabManagerDelegate) {
    assert(Thread.isMainThread)
    delegates.append(WeakTabManagerDelegate(value: delegate))
  }

  func removeDelegate(_ delegate: TabManagerDelegate) {
    assert(Thread.isMainThread)
    for i in 0..<delegates.count {
      let del = delegates[i]
      if delegate === del.get() || del.get() == nil {
        delegates.remove(at: i)
        return
      }
    }
  }

  private(set) var allTabs = [any TabState]()
  private(set) var tabGroups: [TabGroup] = []
  /// Whether tab groups are available. Until they are, no group is created or restored, and any
  /// persisted group is left untouched, so tabs are shown ungrouped.
  var isTabGroupsEnabled = FeatureList.kTabGroupsEnabled.enabled
  private var groupIDsByTabID: [TabState.ID: TabGroup.ID] = [:]
  /// Sync ids for regular tabs in this window. An id already recorded is left as it is.
  private var syncTabIDsByTabID: [TabState.ID: Int32] = [:]

  private var _selectedIndex = -1
  private(set) var isRestoring = false
  private(set) var isBulkDeleting = false

  var selectedIndex: Int {
    return _selectedIndex
  }
  var normalTabSelectedIndex: Int?
  var privateTabSelectedIndex: Int?
  var tempTabs: [any TabState]?
  private weak var rewards: BraveRewards?
  private let profile: any Profile
  private weak var tabGeneratorAPI: BraveTabGeneratorAPI?
  private var domainFrc = Domain.frc()
  private let syncedTabsQueue = DispatchQueue(label: "synced-tabs-queue")
  private var syncTabsTask: DispatchWorkItem?
  private var metricsHeartbeat: Timer?
  private let historyAPI: BraveHistoryAPI?
  public let privateBrowsingManager: PrivateBrowsingManager
  private var forgetTasks: [Bool: [String: Task<Void, Error>]] = [:]
  private let tabCreationFactory: (TabStateFactory.CreateTabParams) -> any TabState

  let windowId: UUID

  /// The property returning only existing tab is NTP for current mode
  var isBrowserEmptyForCurrentMode: Bool {
    guard tabsForCurrentMode.count == 1,
      let tabURL = tabsForCurrentMode.first?.visibleURL,
      tabURL.isNewTabURL
    else {
      return false
    }

    return true
  }

  init(
    windowId: UUID,
    rewards: BraveRewards?,
    braveCore: BraveProfileController?,
    profile: any Profile,
    privateBrowsingManager: PrivateBrowsingManager,
    tabCreationFactory: @escaping (TabStateFactory.CreateTabParams) -> any TabState
  ) {
    assert(Thread.isMainThread)

    self.windowId = windowId
    self.rewards = rewards
    self.profile = profile
    self.tabGeneratorAPI = braveCore?.tabGeneratorAPI
    self.historyAPI = braveCore?.historyAPI
    self.privateBrowsingManager = privateBrowsingManager
    self.tabCreationFactory = tabCreationFactory
    super.init()

    Preferences.Chromium.syncOpenTabsEnabled.observe(from: self)

    domainFrc.delegate = self
    do {
      try domainFrc.performFetch()
    } catch {
      Logger.module.error(
        "Failed to perform fetch of Domains for observing dapps permission changes: \(error.localizedDescription, privacy: .public)"
      )
    }

    // Initially fired and set up after tabs are restored
    metricsHeartbeat = Timer(
      timeInterval: 5.minutes,
      repeats: true,
      block: { [weak self] _ in
        self?.recordTabCountP3A()
      }
    )
  }

  deinit {
    syncTabsTask?.cancel()
  }

  var count: Int {
    assert(Thread.isMainThread)

    return allTabs.count
  }

  var selectedTab: (any TabState)? {
    assert(Thread.isMainThread)
    if !(0..<count ~= _selectedIndex) {
      return nil
    }

    return allTabs[_selectedIndex]
  }

  subscript(index: Int) -> (any TabState)? {
    assert(Thread.isMainThread)

    if index >= allTabs.count {
      return nil
    }
    return allTabs[index]
  }

  var currentDisplayedIndex: Int? {
    assert(Thread.isMainThread)

    guard let selectedTab = self.selectedTab else {
      return nil
    }

    return tabsForTabBar.firstIndex(where: { $0 === selectedTab })
  }

  // What the users sees displayed based on current private browsing mode
  var tabsForCurrentMode: [any TabState] {
    let isPrivate = privateBrowsingManager.isPrivateBrowsing
    return tabs(isPrivate: isPrivate)
  }

  /// A `LocalTabID` for a regular tab. Private tabs are not synced, so they stay at 0.
  /// Swift unit tests abort inside `WebStateID::NewUnique`, so they use a positive stand-in.
  @MainActor private static var nextTestSyncTabID: Int32 = 1

  @MainActor private func syncTabID(isPrivate: Bool) -> Int32 {
    guard !isPrivate else { return 0 }
    if AppConstants.isRunningTest {
      let id = Self.nextTestSyncTabID
      Self.nextTestSyncTabID += 1
      return id
    }
    return TabGroupSyncID.makeSyncTabID()
  }

  /// The sync id to store for `tab`. A private tab stays at 0. An id already recorded, or already
  /// saved on the `SessionTab`, is reused.
  @MainActor private func syncTabID(for tab: some TabState) -> Int32 {
    guard !tab.isPrivate else { return 0 }
    if let syncTabID = syncTabIDsByTabID[tab.id], syncTabID > 0 {
      return syncTabID
    }
    if let saved = SessionTab.from(tabId: tab.id), !saved.isPrivate, saved.syncTabId > 0 {
      syncTabIDsByTabID[tab.id] = saved.syncTabId
      return saved.syncTabId
    }
    let created = syncTabID(isPrivate: false)
    syncTabIDsByTabID[tab.id] = created
    return created
  }

  /// Tabs listed in the tab bar. The selected tab's group replaces the full list
  var tabsForTabBar: [any TabState] {
    guard isTabGroupsEnabled,
      let selectedTab,
      let group = tabGroup(for: selectedTab)
    else {
      return tabsForCurrentMode
    }
    return tabs(in: group)
  }

  var openedWebsitesCount: Int {
    tabsForCurrentMode.filter {
      if let url = $0.visibleURL {
        return url.isWebPage()
      }
      return false
    }.count
  }

  subscript(id: TabState.ID) -> (any TabState)? {
    return allTabs.first(where: { $0.id == id })
  }

  func tabsForCurrentMode(for query: String? = nil) -> [any TabState] {
    if let query = query {
      let isPrivate = privateBrowsingManager.isPrivateBrowsing
      return tabs(isPrivate: isPrivate, query: query)
    } else {
      return tabsForCurrentMode
    }
  }

  func tabsCountForMode(isPrivate: Bool) -> Int {
    return tabs(isPrivate: isPrivate).count
  }

  private func tabs(isPrivate: Bool, query: String? = nil) -> [any TabState] {
    assert(Thread.isMainThread)

    let allTabs = allTabs.filter { $0.isPrivate == isPrivate }

    if let query = query, !query.isEmpty {
      // Display title is the only data that will be present on every situation
      return allTabs.filter {
        $0.displayTitle.localizedCaseInsensitiveContains(query)
          || ($0.visibleURL?.baseDomain?.localizedCaseInsensitiveContains(query) ?? false)
      }
    } else {
      return allTabs
    }
  }

  @MainActor private static var tabManagersInConnectedWindows: [TabManager] {
    UIApplication.shared.connectedScenes
      .compactMap { ($0 as? UIWindowScene)?.browserViewController?.tabManager }
  }

  /// The foreground window when it can hold a group, otherwise the first regular window.
  @MainActor static func tabManagerForRemoteGroup() -> TabManager? {
    let scenes = UIApplication.shared.connectedScenes.compactMap { $0 as? UIWindowScene }
    if let active = scenes.first(where: { $0.activationState == .foregroundActive })?
      .browserViewController?.tabManager,
      active.canGroupTabsForCurrentMode
    {
      return active
    }
    return tabManagersInConnectedWindows.first { $0.canGroupTabsForCurrentMode }
  }

  /// The connected window that already has this group.
  @MainActor static func tabManager(containing groupID: UUID) -> TabManager? {
    tabManagersInConnectedWindows.first { manager in
      manager.tabGroups.contains { $0.id == groupID }
    }
  }

  /// The ids of windows whose scene is dormant, e.g. a window on a now disconnected external
  /// display.
  @MainActor private static var dormantWindowIds: [UUID] {
    UIApplication.shared.openSessions
      .filter { $0.scene == nil }
      .compactMap { BrowserState.getWindowId(from: $0).flatMap(UUID.init(uuidString:)) }
  }

  /// The base domains with an open tab in any window, including windows whose
  /// scene is dormant.
  ///
  /// In-memory tabs are authoritative for a connected window, but a dormant
  /// window has none, so its persisted session is read instead (this can occur
  /// when window was on a now disconnected external display).
  /// - Parameter excluding: A tab to disregard, for callers asking whether a site
  /// remains open elsewhere once this tab is gone.
  /// - Parameter excludedWindowIds: Dormant windows to disregard, e.g. windows being discarded.
  @MainActor private static func openBaseDomainsInAllWindows(
    isPrivate: Bool,
    excluding excludedTab: (any TabState)? = nil,
    excludingWindows excludedWindowIds: [UUID] = []
  ) -> Set<String> {
    let openURLs =
      tabManagersInConnectedWindows
      .flatMap { $0.tabs(isPrivate: isPrivate) }
      .filter { $0 !== excludedTab }
      .compactMap { $0.visibleURL }
    let dormantWindowIds = Self.dormantWindowIds.filter { !excludedWindowIds.contains($0) }
    let dormantURLs =
      dormantWindowIds.isEmpty
      ? [] : SessionTab.allURLs(isPrivate: isPrivate, inWindows: dormantWindowIds)
    return Set((openURLs + dormantURLs).compactMap { $0.urlToShred?.baseDomain })
  }

  /// Function for adding local tabs as synced sessions
  /// This is used when open tabs toggle is enabled in sync settings and browser constructor
  func addRegularTabsToSyncChain() {
    syncTabsTask?.cancel()

    syncTabsTask = DispatchWorkItem { [weak self] in
      guard let self = self, let task = self.syncTabsTask, !task.isCancelled else {
        return
      }

      let regularTabs = self.tabs(isPrivate: false)

      for tab in regularTabs {
        if let url = tab.fetchedURL, !tab.isPrivate, !url.isLocal,
          !InternalURL.isValid(url: url), !url.isInternalURL(for: .readermode)
        {
          tab.browserData?.addTabInfoToSyncedSessions(url: url, displayTitle: tab.displayTitle)
        }
      }
    }

    if let task = self.syncTabsTask {
      DispatchQueue.main.async(execute: task)
    }
  }

  private(set) static var defaultConfiguration = getNewConfiguration(isPrivate: false)
  private(set) static var privateConfiguration = getNewConfiguration(isPrivate: true)

  private class func getNewConfiguration(isPrivate: Bool = false) -> WKWebViewConfiguration {
    assert(
      !FeatureList.kUseProfileWebViewConfiguration.enabled,
      "Creating a web view configuration with this flag enabled is not valid"
    )
    let configuration: WKWebViewConfiguration = .init()
    configuration.websiteDataStore = isPrivate ? sharedNonPersistentStore() : .default()
    configuration.userContentController = WKUserContentController()
    configuration.prepareBraveConfiguration()
    return configuration
  }

  func reset() {
    if !FeatureList.kUseProfileWebViewConfiguration.enabled {
      Self.defaultConfiguration = Self.getNewConfiguration(isPrivate: false)
      Self.privateConfiguration = Self.getNewConfiguration(isPrivate: true)
    }
    for tab in allTabs {
      if tab.isWebViewCreated {
        tab.deleteWebView()
      }
    }
  }

  func clearTabHistory(_ completion: (() -> Void)? = nil) {
    allTabs.filter({ $0.isWebViewCreated }).forEach({
      $0.clearBackForwardList()
      SessionTab.update(
        tabId: $0.id,
        interactionState: $0.sessionData ?? Data(),
        title: $0.title ?? "",
        url: $0.visibleURL ?? TabManager.ntpInteralURL
      )
    })

    completion?()
  }

  func reloadSelectedTab() {
    let tab = selectedTab
    _selectedIndex = -1
    selectTab(tab)
    if let url = selectedTab?.visibleURL {
      selectedTab?.loadRequest(PrivilegedRequest(url: url) as URLRequest)
    }
  }

  func selectTab(_ tab: (any TabState)?, previous: (any TabState)? = nil) {
    assert(Thread.isMainThread)
    let previous = previous ?? selectedTab

    if previous === tab {
      return
    }
    // Convert the global mode to normal/private
    privateBrowsingManager.isPrivateBrowsing = tab?.isPrivate == true

    // Make sure to wipe the private tabs if the user has the pref turned on
    if tab?.isPrivate == false
      && (Preferences.Privacy.privateBrowsingOnly.value
        || !Preferences.Privacy.persistentPrivateBrowsing.value)
    {
      removeAllPrivateTabs()
    }

    if let tab = tab {
      _selectedIndex = allTabs.firstIndex(where: { $0 === tab }) ?? -1
    } else {
      _selectedIndex = -1
    }

    if let previousTab = previous {
      preserveScreenshot(for: previousTab)
    }

    if let t = selectedTab, !t.isWebViewCreated, t.opener == nil {
      selectedTab?.createWebView()
    }
    // The helper is created with the web view, so a restored tab has no group
    // until this point. Set it before the page is realized.
    if let selectedTab {
      updateTabGroupSyncNavigation(for: selectedTab)
    }

    guard tab === selectedTab else {
      Logger.module.error(
        "Expected tab (\(tab?.visibleURL?.absoluteString ?? "nil")) is not selected. Selected index: \(self.selectedIndex)"
      )
      return
    }

    if let tabId = tab?.id {
      SessionTab.setSelected(tabId: tabId)
    }

    UIImpactFeedbackGenerator(style: .light).vibrate()

    if let selectedTab = selectedTab,
      selectedTab.lastCommittedURL == nil,
      !selectedTab.isLoading
    {
      // Realize a zombie tab with restoration data
      restoreTab(selectedTab)
    }

    delegates.forEach { $0.get()?.tabManager(self, didSelectedTabChange: tab, previous: previous) }
    if let tab = previous {
      tab.isVisible = false
    }
    if let tab = selectedTab {
      tab.isVisible = true
    }

    if let tabID = tab?.id {
      SessionTab.touch(tabId: tabID)
    }

    guard let newSelectedTab = tab, let previousTab = previous,
      let newTabUrl = newSelectedTab.visibleURL
    else { return }

    if !privateBrowsingManager.isPrivateBrowsing {
      if previousTab.faviconTabHelper?.displayFavicon == nil {
        adsRewardsLog.warning("No favicon found in tab to report to rewards panel")
      }
      rewards?.reportTabUpdated(
        tab: previousTab,
        isSelected: false,
        isPrivate: previousTab.isPrivate
      )

      if newSelectedTab.faviconTabHelper?.displayFavicon == nil && !newTabUrl.isLocal {
        adsRewardsLog.warning("No favicon found in tab to report to rewards panel")
      }
      rewards?.reportTabUpdated(
        tab: newSelectedTab,
        isSelected: true,
        isPrivate: newSelectedTab.isPrivate
      )
    }
  }

  // Called by other classes to signal that they are entering/exiting private mode
  // This is called by TabTrayVC when the private mode button is pressed and BEFORE we've switched to the new mode
  // we only want to remove all private tabs when leaving PBM and not when entering.
  func willSwitchTabMode(leavingPBM: Bool) {
    if leavingPBM {
      if Preferences.Privacy.privateBrowsingOnly.value
        || !Preferences.Privacy.persistentPrivateBrowsing.value
      {
        removeAllPrivateTabs()
      }
    }
  }

  /// Called to turn selectedIndex back to -1
  func resetSelectedIndex() {
    _selectedIndex = -1
  }

  @MainActor func addPopupForParentTab(
    _ parentTab: any TabState
  ) -> any TabState {
    var wkConfiguration: WKWebViewConfiguration?
    if !FeatureList.kUseProfileWebViewConfiguration.enabled {
      wkConfiguration = parentTab.configuration
    }
    let popup = tabCreationFactory(
      .init(
        profile: parentTab.profile,
        initialConfiguration: wkConfiguration
      )
    )
    configureTab(
      popup,
      request: nil,
      afterTab: parentTab,
      flushToDisk: true,
      zombie: true,
      isPopup: true
    )
    return popup
  }

  @discardableResult
  @MainActor func addTabAndSelect(
    _ request: URLRequest! = nil,
    afterTab: (any TabState)? = nil,
    isPrivate: Bool
  ) -> any TabState {
    let tab = addTab(request, afterTab: afterTab, isPrivate: isPrivate)
    selectTab(tab)
    return tab
  }

  @MainActor func addTabsForURLs(_ urls: [URL], isPrivate: Bool = false) {
    assert(Thread.isMainThread)

    if urls.isEmpty {
      return
    }
    // When bulk adding tabs don't notify delegates until we are done
    self.isRestoring = true

    var tabs = [any TabState]()
    for url in urls {
      let request =
        InternalURL.isValid(url: url)
        ? PrivilegedRequest(url: url) as URLRequest : URLRequest(url: url)
      let tab = self.addTab(
        request,
        flushToDisk: false,
        zombie: true,
        isPrivate: isPrivate
      )
      tab.lastTitle = url.absoluteDisplayString
      tab.setVirtualURL(url)
      tabs.append(tab)
    }

    // Select the most recent.
    self.selectTab(tabs.last)
    self.isRestoring = false
    // Okay now notify that we bulk-loaded so we can adjust counts and animate changes.
    delegates.forEach { $0.get()?.tabManagerDidAddTabs(self) }
  }

  @discardableResult
  @MainActor func addTab(
    _ request: URLRequest? = nil,
    afterTab: (any TabState)? = nil,
    flushToDisk: Bool = true,
    zombie: Bool = false,
    id: UUID? = nil,
    lastActiveTime: Date? = nil,
    isPrivate: Bool
  ) -> any TabState {
    assert(Thread.isMainThread)

    let tabId = id ?? UUID()
    var initialConfiguration: WKWebViewConfiguration?
    if !FeatureList.kUseProfileWebViewConfiguration.enabled {
      initialConfiguration = isPrivate ? Self.privateConfiguration : Self.defaultConfiguration
    }
    let tab = tabCreationFactory(
      .init(
        id: tabId,
        profile: isPrivate ? profile.offTheRecordProfile : profile,
        initialConfiguration: initialConfiguration,
        lastActiveTime: lastActiveTime
      )
    )
    configureTab(
      tab,
      request: request,
      afterTab: afterTab,
      flushToDisk: flushToDisk,
      zombie: zombie
    )
    return tab
  }

  func moveTab(_ tab: some TabState, toIndex visibleToIndex: Int) {
    assert(Thread.isMainThread)

    let currentTabs = tabs(isPrivate: tab.isPrivate)

    let toTab = currentTabs[visibleToIndex]

    guard let fromIndex = allTabs.firstIndex(where: { $0 === tab }),
      let toIndex = allTabs.firstIndex(where: { $0 === toTab })
    else {
      return
    }

    let previousGroupOrder = syncedGroupOrders(containing: [tab])

    // Make sure to save the selected tab before updating the tabs list
    let previouslySelectedTab = selectedTab

    let tab = allTabs.remove(at: fromIndex)
    allTabs.insert(tab, at: toIndex)

    if let previouslySelectedTab = previouslySelectedTab,
      let previousSelectedIndex = allTabs.firstIndex(where: { $0 === previouslySelectedTab })
    {
      _selectedIndex = previousSelectedIndex
    }

    saveTabOrder()
    pushGroupReorders(from: previousGroupOrder)
  }

  func moveTabs(_ tabs: [TabState.ID], toIndex index: Int) {
    assert(Thread.isMainThread)

    let tabsToMove = tabs.compactMap { id in
      allTabs.first(where: { $0.id == id })
    }
    let isPrivate = tabsToMove.first?.isPrivate ?? false

    guard !tabsToMove.isEmpty, tabsToMove.allSatisfy({ $0.isPrivate == isPrivate }) else { return }

    let previousGroupOrder = syncedGroupOrders(containing: tabsToMove)

    // Save the selected tab before updating the tabs list
    let previouslySelectedTab = selectedTab

    // Remove all tabs to move from their current positions (in reverse order to maintain indices)
    var removedTabs: [any TabState] = []
    for tabToMove in tabsToMove.reversed() {
      if let fromIndex = allTabs.firstIndex(where: { $0 === tabToMove }) {
        let tab = allTabs.remove(at: fromIndex)
        removedTabs.insert(tab, at: 0)
      }
    }

    // Calculate insertion index in the current mode tabs after removals
    let currentTabsAfterRemovals = tabsForCurrentMode
    let insertionIndex = min(index, currentTabsAfterRemovals.count)

    // Find the corresponding index in allTabs
    let adjustedIndex: Int
    if insertionIndex >= currentTabsAfterRemovals.count {
      // Insert at the end of this mode's tabs
      adjustedIndex = allTabs.count
    } else {
      // Insert before the tab at the insertion index
      let targetTab = currentTabsAfterRemovals[insertionIndex]
      adjustedIndex = allTabs.firstIndex(where: { $0 === targetTab }) ?? allTabs.count
    }

    // Insert all tabs at the target position
    allTabs.insert(contentsOf: removedTabs, at: adjustedIndex)

    // Restore the selected index if needed
    if let previouslySelectedTab = previouslySelectedTab,
      let previousSelectedIndex = allTabs.firstIndex(where: { $0 === previouslySelectedTab })
    {
      _selectedIndex = previousSelectedIndex
    }

    saveTabOrder()
    pushGroupReorders(from: previousGroupOrder)
  }

  private func saveTabOrder() {
    if Preferences.Privacy.privateBrowsingOnly.value
      || (privateBrowsingManager.isPrivateBrowsing
        && !Preferences.Privacy.persistentPrivateBrowsing.value)
    {
      return
    }
    let allTabIds = allTabs.compactMap { $0.id }
    SessionTab.saveTabOrder(tabIds: allTabIds)
  }

  @MainActor func configureTab(
    _ tab: some TabState,
    request: URLRequest?,
    afterTab parent: (any TabState)? = nil,
    flushToDisk: Bool,
    zombie: Bool,
    isPopup: Bool = false
  ) {
    assert(Thread.isMainThread)
    var request = request
    let isPrivate = tab.isPrivate
    let isPersistentTab =
      !isPrivate
      || (isPrivate && !Preferences.Privacy.privateBrowsingOnly.value
        && Preferences.Privacy.persistentPrivateBrowsing.value)

    // WebKit can sometimes return a URL that isn't valid at all!
    // Do not allow configuring a tab with a Bookmarklet or Javascript URL
    if let requestURL = request?.url,
      NSURL(idnString: requestURL.absoluteString) == nil || requestURL.isBookmarklet
    {
      request?.url = TabManager.aboutBlankBlockedURL
    }

    if isPersistentTab {
      SessionTab.createIfNeeded(
        windowId: windowId,
        tabId: tab.id,
        title: Strings.newTab,
        tabURL: request?.url ?? TabManager.ntpInteralURL,
        isPrivate: isPrivate,
        syncTabId: syncTabID(for: tab)
      )
    }

    delegates.forEach { $0.get()?.tabManager(self, willAddTab: tab) }

    let selectedTabBeforeInsert = selectedTab
    if parent == nil || parent?.isPrivate != tab.isPrivate {
      allTabs.append(tab)
    } else if let parent = parent, var insertIndex = allTabs.firstIndex(where: { $0 === parent }) {
      insertIndex += 1
      while insertIndex < allTabs.count && allTabs[insertIndex].isDescendentOf(parent) {
        insertIndex += 1
      }
      if isPopup {
        tab.opener = parent
      } else {
        tab.orderingParent = parent
      }
      allTabs.insert(tab, at: insertIndex)
    }

    if let selectedTabBeforeInsert, selectedTab !== selectedTabBeforeInsert {
      _selectedIndex = allTabs.firstIndex(where: { $0 === selectedTabBeforeInsert }) ?? -1
    }

    delegates.forEach { $0.get()?.tabManager(self, didAddTab: tab) }

    if !zombie {
      tab.createWebView()
      updateTabGroupSyncNavigation(for: tab)

      if let request = request {
        tab.loadRequest(request)
      } else if !isPopup {
        tab.loadRequest(PrivilegedRequest(url: TabManager.ntpInteralURL) as URLRequest)
      }
    } else {
      // Set virtual urls for unrealized/zombie tabs
      if let request = request {
        tab.setVirtualURL(request.url)
      } else if !isPopup {
        tab.setVirtualURL(TabManager.ntpInteralURL)
      }
    }

    // Ignore on restore.
    if flushToDisk && !zombie && isPersistentTab {
      saveTab(tab, saveOrder: true)
    }
  }

  func saveAllTabs(synchronously: Bool = false) {
    if Preferences.Privacy.privateBrowsingOnly.value
      || (privateBrowsingManager.isPrivateBrowsing
        && !Preferences.Privacy.persistentPrivateBrowsing.value)
    {
      return
    }

    let tabs =
      Preferences.Privacy.persistentPrivateBrowsing.value ? allTabs : tabs(isPrivate: false)
    SessionTab.updateAll(
      synchronously: synchronously,
      tabs: tabs.compactMap({
        if let sessionData = $0.sessionData {
          return ($0.id, sessionData, $0.title ?? "", $0.visibleURL ?? TabManager.ntpInteralURL)
        }
        return nil
      })
    )
  }

  func saveTab(_ tab: some TabState, saveOrder: Bool = false) {
    if Preferences.Privacy.privateBrowsingOnly.value
      || (tab.isPrivate && !Preferences.Privacy.persistentPrivateBrowsing.value)
    {
      return
    }
    SessionTab.update(
      tabId: tab.id,
      interactionState: tab.sessionData ?? Data(),
      title: tab.title ?? "",
      url: tab.visibleURL ?? TabManager.ntpInteralURL
    )
    if saveOrder {
      saveTabOrder()
    }
  }

  /// Forget all data for websites with a pending Auto Shred.
  /// Will forget all data instantly with no delay.
  ///
  /// This covers websites set to Auto Shred on app exit, as well as websites set to Auto Shred
  /// when the site is closed that have no open tab. The latter is required because the delayed
  /// task started in `forgetDataDelayed(for:in:delay:)` does not survive app termination.
  ///
  /// Must be called after tabs are restored so that open tabs are taken into account.
  func forgetDataWithPendingShredOnStartup() {
    guard BraveCore.FeatureList.kBraveShredFeature.enabled else { return }
    Task { @MainActor in
      // Private tabs use a non-persistent data store, so only regular tabs can keep a website's
      // persistent data alive across launches.
      let openBaseDomains = Self.openBaseDomainsInAllWindows(isPrivate: false)
      let isSiteClosed: (URL) -> Bool = { url in
        guard let baseDomain = url.urlToShred?.baseDomain else { return false }
        return !openBaseDomains.contains(baseDomain)
      }

      var urlsToShred: Set<URL> = []
      guard let braveShieldsSettings = BraveShieldsSettingsServiceFactory.get(profile: profile)
      else { return }
      // Auto Shred settings are per domain, but history can hold many URLs per domain, so
      // cache the lookups.
      var shredLevelCache: [String: SiteShredLevel] = [:]
      func shouldShred(_ url: URL, considerAllShieldsOption: Bool) -> Bool {
        let cacheKey = "\(url.domainURL.absoluteString)\(considerAllShieldsOption)"
        let shredLevel: SiteShredLevel
        if let cachedShredLevel = shredLevelCache[cacheKey] {
          shredLevel = cachedShredLevel
        } else {
          shredLevel =
            braveShieldsSettings.autoShredMode(
              for: url,
              considerAllShieldsOption: considerAllShieldsOption
            ).siteShredLevel
          shredLevelCache[cacheKey] = shredLevel
        }
        switch shredLevel {
        case .never:
          return false
        case .appExit:
          return true
        case .whenSiteClosed:
          return isSiteClosed(url)
        }
      }

      // iterate over WKWebsiteDataStore data records
      let dataRecords = await WKWebsiteDataStore.default().dataRecords(
        ofTypes: WKWebsiteDataStore.allWebsiteDataTypesIncludingPrivate()
      )
      for record in dataRecords {
        if let url = URL(string: "https://" + record.displayName),
          shouldShred(url, considerAllShieldsOption: true)
        {
          urlsToShred.insert(url)
        }
      }
      if Preferences.Shields.shredHistoryItems.value {
        // if user enabled shred and/or shred history but does not have data
        // in WKWebsiteDataStore, we still need to shred it.
        if let historyNodes = await historyAPI?.search(
          withQuery: nil,
          options: HistorySearchOptions(
            maxCount: 0,
            hostnameSuffix: nil,
            duplicateHandling: .removeAll,
            begin: nil,
            end: nil
          )
        ) {
          for node in historyNodes
          where shouldShred(node.url, considerAllShieldsOption: false) {
            urlsToShred.insert(node.url)
          }
        }
        // Similar to history above for Recently Closed tabs
        for tab in RecentlyClosed.all() {
          if let url = URL(string: tab.url), shouldShred(url, considerAllShieldsOption: false) {
            urlsToShred.insert(url)
          }
        }
      }
      guard !urlsToShred.isEmpty else { return }
      await forgetData(for: Array(urlsToShred))
    }
  }

  /// Forget all data for websites if the website has Auto Shred set to site
  /// tabs closed. A delay allows us to cancel this Auto Shred in case the user goes back to
  /// this website.
  ///
  /// - Parameters:
  ///   - url: The url of the website to forget
  ///   - tab: The tab in which the website is or was open in
  ///   - delayInSeconds: Only attempt to forget the content after a short delay (default: 30s)
  ///   - checkOtherTabs: Check if other tabs are open for the given domain
  @MainActor func forgetDataIfNeeded(
    for url: URL,
    in tab: some TabState
  ) {
    guard FeatureList.kBraveShredFeature.enabled else { return }
    guard let url = url.urlToShred,
      let baseDomain = url.baseDomain
    else { return }
    forgetTasks[tab.isPrivate]?[baseDomain]?.cancel()
    let shredLevel =
      tab.braveShieldsHelper?.shredLevel(
        for: url,
        considerAllShieldsOption: true
      ) ?? .never

    switch shredLevel {
    case .never:
      return
    case .appExit:
      // Will be Shred on startup at next launch in `forgetDataWithPendingShredOnStartup()`.
      return
    case .whenSiteClosed:
      // Ensure that no other tabs are open for this domain
      let openBaseDomains = Self.openBaseDomainsInAllWindows(
        isPrivate: tab.isPrivate,
        excluding: tab
      )
      guard !openBaseDomains.contains(baseDomain) else { return }
      // If the app terminates before this delayed task runs, it is recovered on startup at the
      // next launch in `forgetDataWithPendingShredOnStartup()`.
      forgetDataDelayed(for: url, in: tab, delay: 30)
    }
  }

  /// Forget all data for websites set to Auto Shred when the site is closed whose tabs were open
  /// in the given discarded windows.
  ///
  /// Tabs in a discarded window are closed without going through `removeTab`. Must be called
  /// before the windows' persisted tabs are deleted.
  @MainActor static func forgetDataForDiscardedWindows(_ windowIds: [UUID]) {
    // With no connected window, the next window to restore picks these sites up in
    // `forgetDataWithPendingShredOnStartup()`.
    guard FeatureList.kBraveShredFeature.enabled, !windowIds.isEmpty,
      let tabManager = tabManagersInConnectedWindows.first
    else { return }
    for isPrivate in [false, true] {
      let urls = SessionTab.allURLs(isPrivate: isPrivate, inWindows: windowIds)
      guard !urls.isEmpty else { continue }
      tabManager.forgetDataForClosedTabs(
        urls: urls,
        isPrivate: isPrivate,
        excludingWindows: windowIds
      )
    }
  }

  @MainActor private func forgetDataForClosedTabs(
    urls: [URL],
    isPrivate: Bool,
    excludingWindows windowIds: [UUID]
  ) {
    let openBaseDomains = Self.openBaseDomainsInAllWindows(
      isPrivate: isPrivate,
      excludingWindows: windowIds
    )
    var checkedBaseDomains: Set<String> = []
    let urlsToShred = urls.compactMap(\.urlToShred).filter { url in
      guard let baseDomain = url.baseDomain, !openBaseDomains.contains(baseDomain),
        checkedBaseDomains.insert(baseDomain).inserted
      else { return false }
      return shredLevel(for: url, isPrivate: isPrivate) == .whenSiteClosed
    }
    guard !urlsToShred.isEmpty else { return }
    let dataStore = websiteDataStore(isPrivate: isPrivate)
    Task {
      await forgetData(for: urlsToShred, dataStore: dataStore)
    }
  }

  /// The Auto Shred level for `url`, for when no `TabState` is available to ask its
  /// `BraveShieldsTabHelper`.
  @MainActor private func shredLevel(for url: URL, isPrivate: Bool) -> SiteShredLevel {
    let profile = isPrivate ? profile.offTheRecordProfile : profile
    return BraveShieldsSettingsServiceFactory.get(profile: profile)?.autoShredMode(
      for: url,
      considerAllShieldsOption: true
    ).siteShredLevel ?? .never
  }

  private var websiteDataStoreForCurrentMode: WKWebsiteDataStore {
    websiteDataStore(isPrivate: privateBrowsingManager.isPrivateBrowsing)
  }

  private func websiteDataStore(isPrivate isPrivateBrowsing: Bool) -> WKWebsiteDataStore {
    let profile = isPrivateBrowsing ? profile.offTheRecordProfile : profile
    if FeatureList.kUseProfileWebViewConfiguration.enabled {
      let configuration = BraveWebViewConfiguration(profile: profile)
      return configuration.websiteDataStore
    } else {
      let configuration =
        profile.isOffTheRecord ? Self.privateConfiguration : Self.defaultConfiguration
      return configuration.websiteDataStore
    }
  }

  @MainActor private var tabManagersInOtherWindows: [TabManager] {
    Self.tabManagersInConnectedWindows.filter { $0 !== self }
  }

  /// Closes the tabs whose URL matches `shouldClose` in this window.
  ///
  /// The selected tab is closed last, otherwise `removeTab` could select another tab that is
  /// about to be closed, reloading a website whose data is being wiped.
  @discardableResult
  @MainActor private func closeTabsToShred(
    isPrivate: Bool,
    where shouldClose: @escaping (URL) -> Bool
  ) -> [any TabState] {
    let tabsToClose = tabs(isPrivate: isPrivate).filter {
      $0.visibleURL.map(shouldClose) ?? false
    }
    return removeTabsToShred(tabsToClose)
  }

  /// Removes `tabs`, deleting their web views first, with the selected tab removed last.
  @discardableResult
  @MainActor private func removeTabsToShred(_ tabs: [any TabState]) -> [any TabState] {
    var tabsToClose = tabs
    if let index = tabsToClose.firstIndex(where: { $0 === selectedTab }) {
      tabsToClose.append(tabsToClose.remove(at: index))
    }
    for tabToClose in tabsToClose {
      // The Tab's WebView is not deinitialized immediately, so it's possible the
      // WebView still stores data after we shred but before the WebView is deinitialized.
      // Delete the web view to prevent data being stored after data is Shred.
      tabToClose.deleteWebView()
      removeTab(tabToClose)
    }
    return tabsToClose
  }

  /// Closes the tabs whose URL matches `shouldClose` in every other window, including windows
  /// whose scene is dormant.
  ///
  /// Website data stores are shared between windows, so a shred would otherwise leave a live tab
  /// in another window pointing at wiped data, free to write more of it. A dormant window has no
  /// live tabs, but would restore the shredded site when reconnected, so its persisted tabs are
  /// deleted instead.
  @MainActor private func closeTabsToShredInOtherWindows(
    isPrivate: Bool,
    where shouldClose: @escaping (URL) -> Bool
  ) {
    for tabManager in tabManagersInOtherWindows {
      tabManager.closeTabsToShred(isPrivate: isPrivate, where: shouldClose)
    }
    let dormantWindowIds = Self.dormantWindowIds
    if !dormantWindowIds.isEmpty {
      SessionTab.deleteAll(isPrivate: isPrivate, inWindows: dormantWindowIds, where: shouldClose)
    }
  }

  /// Closes the tabs whose URL matches `shouldClose` in every window.
  ///
  /// - Returns: The tabs closed in this window.
  @discardableResult
  @MainActor private func closeTabsToShredInAllWindows(
    isPrivate: Bool,
    where shouldClose: @escaping (URL) -> Bool
  ) -> [any TabState] {
    let closedTabs = closeTabsToShred(isPrivate: isPrivate, where: shouldClose)
    closeTabsToShredInOtherWindows(isPrivate: isPrivate, where: shouldClose)
    return closedTabs
  }

  /// Shreds data for a set of tabs and returns tabs that are to be shredded/removed.
  @MainActor func shredDataForTabs(_ tabs: [any TabState]) -> Set<TabState.ID> {
    let isPrivateBrowsing = privateBrowsingManager.isPrivateBrowsing
    let urlsToShred = Set(tabs.compactMap(\.visibleURL?.urlToShred))
    let tabsToRemove = closeTabsToShredInAllWindows(isPrivate: isPrivateBrowsing) {
      $0.urlToShred.map(urlsToShred.contains) ?? false
    }
    Task {
      await forgetData(for: Array(urlsToShred), dataStore: websiteDataStoreForCurrentMode)
    }
    return Set(tabsToRemove.map(\.id))
  }

  @MainActor func shredAllTabsForCurrentMode() {
    let isPrivateBrowsing = privateBrowsingManager.isPrivateBrowsing
    let urlsToShred = Set(tabs(isPrivate: isPrivateBrowsing).compactMap(\.visibleURL?.urlToShred))
    let baseDomainsToShred = Set(urlsToShred.compactMap(\.baseDomain))
    isBulkDeleting = true
    removeTabsToShred(tabs(isPrivate: isPrivateBrowsing))
    isBulkDeleting = false
    delegates.forEach { $0.get()?.tabManagerDidRemoveAllTabs(self, toast: nil) }
    closeTabsToShredInOtherWindows(isPrivate: isPrivateBrowsing) {
      guard let baseDomain = $0.urlToShred?.baseDomain else { return false }
      return baseDomainsToShred.contains(baseDomain)
    }
    Task {
      await forgetData(for: Array(urlsToShred), dataStore: websiteDataStoreForCurrentMode)
    }
  }

  @MainActor func shredData(for url: URL, in tab: some TabState) {
    guard let url = url.urlToShred,
      let baseDomain = url.baseDomain
    else { return }

    closeTabsToShredInAllWindows(isPrivate: tab.isPrivate) {
      $0.urlToShred?.baseDomain == baseDomain
    }

    Task {
      // Forget all the data
      await forgetData(for: url, in: tab)
    }
  }

  /// Start a task to delete all data for this url
  /// The task may be delayed in case we want to cancel it
  @MainActor private func forgetDataDelayed(
    for url: URL,
    in tab: some TabState,
    delay: TimeInterval
  ) {
    guard let url = url.urlToShred,
      let baseDomain = url.baseDomain
    else { return }
    let isPrivate = tab.isPrivate
    let dataStore = tab.configuration?.websiteDataStore
    forgetTasks[isPrivate] = forgetTasks[isPrivate] ?? [:]
    // Start a task to delete all data for this etldP1
    // The task may be delayed in case we want to cancel it
    forgetTasks[isPrivate]?[baseDomain] = Task { [weak tab] in
      try await Task.sleep(seconds: delay)
      // A closed tab's live WebView keeps writing Local Storage after it is deleted. The tab may
      // instead still be open, having navigated away from the site, so only delete closed ones.
      if let tab,
        !Self.tabManagersInConnectedWindows.contains(where: { tabManager in
          tabManager.allTabs.contains { $0 === tab }
        })
      {
        tab.deleteWebView()
      }
      await self.forgetData(for: [url], dataStore: dataStore)
      self.forgetTasks[isPrivate]?.removeValue(forKey: baseDomain)
    }
  }

  @MainActor private func forgetData(for url: URL, in tab: (any TabState)?) async {
    await forgetData(for: [url], dataStore: tab?.configuration?.websiteDataStore)

    ContentBlockerManager.log.debug("Cleared website data for `\(url.baseDomain ?? "")`")
    if let baseDomain = url.baseDomain, let tab {
      forgetTasks[tab.isPrivate]?.removeValue(forKey: baseDomain)
    }
  }

  @MainActor private func forgetData(for urls: [URL], dataStore: WKWebsiteDataStore? = nil) async {
    let urls = urls.compactMap(\.urlToShred)
    let baseDomains = Set(urls.compactMap { $0.baseDomain })
    guard !baseDomains.isEmpty else { return }

    let dataStore = dataStore ?? WKWebsiteDataStore.default()
    // Delete 1P data records
    await dataStore.deleteDataRecords(
      forDomains: baseDomains
    )

    if BraveCore.FeatureList.kBraveShredCacheData.enabled {
      // Delete all cache data (otherwise 3P cache entries left behind
      // are visible in Manage Website Data view brave-browser #41095)
      let cacheTypes = Set([
        WKWebsiteDataTypeMemoryCache, WKWebsiteDataTypeDiskCache,
        WKWebsiteDataTypeOfflineWebApplicationCache,
      ])
      let cacheRecords = await dataStore.dataRecords(ofTypes: cacheTypes)
      await dataStore.removeData(ofTypes: cacheTypes, for: cacheRecords)
    }

    // Delete the history for forgotten websites
    if let historyAPI = self.historyAPI, Preferences.Shields.shredHistoryItems.value {
      // if we're only forgetting 1 site, we can query history by it's domain
      let query = urls.count == 1 ? urls.first?.baseDomain : nil

      let nodes = await historyAPI.search(
        withQuery: query,
        options: HistorySearchOptions(
          maxCount: 0,
          hostnameSuffix: nil,
          duplicateHandling: .keepAll,
          begin: nil,
          end: nil
        )
      ).filter { node in
        guard let baseDomain = node.url.baseDomain else { return false }
        return baseDomains.contains(baseDomain)
      }
      historyAPI.removeHistory(for: nodes)
    }

    if Preferences.Shields.shredHistoryItems.value {
      RecentlyClosed.remove(baseDomains: baseDomains)
      RecentSearch.remove(baseDomains: baseDomains)
    }

    for url in urls {
      await FaviconFetcher.deleteCache(for: url)
    }
  }

  /// Cancel a forget data request in case we navigate back to the tab within a certain period
  @MainActor func cancelForgetData(for url: URL, in tab: some TabState) {
    guard let etldPlusOne = url.urlToShred?.baseDomain else { return }
    forgetTasks[tab.isPrivate]?[etldPlusOne]?.cancel()
    forgetTasks[tab.isPrivate]?.removeValue(forKey: etldPlusOne)
  }

  @MainActor func removeTab(_ tab: any TabState) {
    guard let removalIndex = allTabs.firstIndex(where: { $0 === tab }) else {
      Logger.module.debug("Could not find index of tab to remove")
      return
    }

    if let url = tab.visibleURL {
      // Check if this data needs to be forgotten
      forgetDataIfNeeded(for: url, in: tab)
    }

    if tab.isPrivate {
      // Only when ALL tabs are dead, we clean up.
      // This is because other tabs share the same data-store.
      if tabsCountForMode(isPrivate: true) <= 1 {
        removeAllBrowsingDataForTab(tab)

        if !FeatureList.kUseProfileWebViewConfiguration.enabled {
          // After clearing the very last webview from the storage, give it a blank persistent store
          // This is the only way to guarantee that the last reference to the shared persistent store
          // reaches zero and destroys all its data.
          Self.nonPersistentDataStore = nil
          Self.privateConfiguration = Self.getNewConfiguration(isPrivate: true)
        }
      }
    }

    let oldSelectedTab = selectedTab

    delegates.forEach { $0.get()?.tabManager(self, willRemoveTab: tab) }

    // The index of the tab in its respective tab grouping. Used to figure out which tab is next
    var currentTabs = tabs(isPrivate: tab.isPrivate)

    var tabIndex: Int = -1
    if let oldTab = oldSelectedTab {
      tabIndex = currentTabs.firstIndex(where: { $0 === oldTab }) ?? -1
    }

    let prevCount = count
    allTabs.remove(at: removalIndex)
    let wasInTabGroup = groupIDsByTabID[tab.id] != nil
    removeFromTabGroup(tab)

    SessionTab.delete(tabId: tab.id)
    if wasInTabGroup {
      // Deleting a persisted tab doesn't delete its group, a group is deleted with its last tab
      SessionTabGroup.deleteAllEmpty()
    }

    currentTabs = tabs(isPrivate: tab.isPrivate)

    // Let's select the tab to be selected next.
    if let oldTab = oldSelectedTab, tab !== oldTab {
      // If it wasn't the selected tab we removed, then keep it like that.
      // It might have changed index, so we look it up again.
      _selectedIndex = allTabs.firstIndex(where: { $0 === oldTab }) ?? -1
    } else if let parentTab = tab.opener,
      currentTabs.count > 1,
      let newTab = currentTabs.reduce(
        currentTabs.first,
        { currentBestTab, tab2 in
          if let tab1 = currentBestTab, let time1 = tab1.lastActiveTime {
            if let time2 = tab2.lastActiveTime {
              return time1 <= time2 ? tab2 : tab1
            }
            return tab1
          } else {
            return tab2
          }
        }
      ), parentTab === newTab, tab !== newTab, newTab.lastActiveTime != nil
    {
      // We select the most recently visited tab, only if it is also the parent tab of the closed tab.
      _selectedIndex = allTabs.firstIndex(where: { $0 === newTab }) ?? -1
    } else {
      // By now, we've just removed the selected one, and no previously loaded
      // tabs. So let's load the final one in the tab tray.
      if tabIndex == currentTabs.count {
        tabIndex -= 1
      }

      if let currentTab = currentTabs[safe: tabIndex] {
        _selectedIndex = allTabs.firstIndex(where: { $0 === currentTab }) ?? -1
      } else {
        _selectedIndex = -1
      }
    }

    assert(count == prevCount - 1, "Make sure the tab count was actually removed")

    delegates.forEach { $0.get()?.tabManager(self, didRemoveTab: tab) }

    if currentTabs.isEmpty {
      addTab(isPrivate: tab.isPrivate)
    }

    // If the removed tab was selected, find the new tab to select.
    if selectedTab != nil {
      selectTab(selectedTab, previous: oldSelectedTab)
    } else {
      selectTab(allTabs.last, previous: oldSelectedTab)
    }
  }

  private static var nonPersistentDataStore: WKWebsiteDataStore?
  static func sharedNonPersistentStore() -> WKWebsiteDataStore {
    if let dataStore = nonPersistentDataStore {
      return dataStore
    }

    let dataStore = WKWebsiteDataStore.nonPersistent()
    nonPersistentDataStore = dataStore
    return dataStore
  }

  /// Removes all private tabs from the manager without notifying delegates.
  private func removeAllPrivateTabs() {
    // reset the selectedTabIndex if we are on a private tab because we will be removing it.
    if selectedTab?.isPrivate == true {
      _selectedIndex = -1
    }

    allTabs.forEach { tab in
      if tab.isPrivate {
        tab.view.removeFromSuperview()
        removeAllBrowsingDataForTab(tab)
      }
    }

    Self.nonPersistentDataStore = nil

    allTabs = tabs(isPrivate: false)
  }

  func removeAllBrowsingDataForTab(
    _ tab: some TabState,
    completionHandler: @escaping () -> Void = {}
  ) {
    guard let configuration = tab.configuration else {
      completionHandler()
      return
    }
    let dataTypes = WKWebsiteDataStore.allWebsiteDataTypes()
    configuration.websiteDataStore.removeData(
      ofTypes: dataTypes,
      modifiedSince: Date.distantPast,
      completionHandler: completionHandler
    )
  }

  @MainActor func removeTabsWithUndoToast(_ tabs: [any TabState]) {
    isBulkDeleting = true
    tempTabs = tabs
    var tabsCopy = tabs

    // Remove the current tab last to prevent switching tabs while removing tabs
    if let selectedTab = selectedTab {
      if let selectedIndex = tabsCopy.firstIndex(where: { $0 === selectedTab }) {
        let removed = tabsCopy.remove(at: selectedIndex)
        removeTabs(tabsCopy)
        removeTab(removed)
      } else {
        removeTabs(tabsCopy)
      }
    }
    for tab in tabs {
      tab.hideContent()
    }
    var toast: ButtonToast?
    if let numberOfTabs = tempTabs?.count, numberOfTabs > 0 {
      toast = ButtonToast(
        labelText: String.localizedStringWithFormat(Strings.tabsDeleteAllUndoTitle, numberOfTabs),
        buttonText: Strings.tabsDeleteAllUndoAction,
        completion: { [weak self] buttonPressed in
          guard let self else { return }
          if buttonPressed {
            self.undoCloseTabs()
            for delegate in self.delegates {
              delegate.get()?.tabManagerDidAddTabs(self)
            }
          }
          self.eraseUndoCache()
        }
      )
    }

    isBulkDeleting = false
    delegates.forEach { $0.get()?.tabManagerDidRemoveAllTabs(self, toast: toast) }
  }

  @MainActor func undoCloseTabs() {
    guard let tempTabs = self.tempTabs, !tempTabs.isEmpty else {
      return
    }

    let tabsCopy = tabs(isPrivate: false)

    restoreDeletedTabs(tempTabs)
    self.isRestoring = true

    for tab in tempTabs {
      tab.showContent(true)
    }

    let tab = tempTabs.first
    if tab?.isPrivate == false {
      removeTabs(tabsCopy)
    }
    selectTab(tab)

    self.isRestoring = false
    delegates.forEach { $0.get()?.tabManagerDidRestoreTabs(self) }
    self.tempTabs?.removeAll()
    if let tab = allTabs.first {
      tab.createWebView()
      updateTabGroupSyncNavigation(for: tab)
    }
  }

  func eraseUndoCache() {
    tempTabs?.removeAll()
  }

  @MainActor func removeTabs(_ tabs: [any TabState]) {
    for tab in tabs {
      self.removeTab(tab)
    }
  }

  @MainActor func removeAll() {
    isBulkDeleting = true
    removeTabs(self.allTabs)
    isBulkDeleting = false
    delegates.forEach { $0.get()?.tabManagerDidRemoveAllTabs(self, toast: nil) }
  }

  @MainActor func removeAllTabsForPrivateMode(isPrivate: Bool, isActiveTabIncluded: Bool = true) {
    isBulkDeleting = true

    var tabsToDelete = tabs(isPrivate: isPrivate)
    if !isActiveTabIncluded, let selectedTab,
      let index = tabsToDelete.firstIndex(where: { $0.id == selectedTab.id })
    {
      tabsToDelete.remove(at: index)
    }
    removeTabs(tabsToDelete)

    isBulkDeleting = false
    // No change needed here regarding to isActiveTabIncluded
    // Toast value is nil and TabsBarViewController is updating the from current tabs
    delegates.forEach { $0.get()?.tabManagerDidRemoveAllTabs(self, toast: nil) }
  }

  @MainActor func removeAllForCurrentMode(isActiveTabIncluded: Bool = true) {
    removeAllTabsForPrivateMode(
      isPrivate: privateBrowsingManager.isPrivateBrowsing,
      isActiveTabIncluded: isActiveTabIncluded
    )
  }

  func getIndex(_ tab: some TabState) -> Int? {
    assert(Thread.isMainThread)

    for i in 0..<count where allTabs[i] === tab {
      return i
    }

    assertionFailure("Tab not in tabs list")
    return nil
  }

  func getTabForURL(_ url: URL, isPrivate: Bool) -> (any TabState)? {
    assert(Thread.isMainThread)

    let tab = allTabs.filter {
      guard let tabURL = $0.visibleURL, $0.isPrivate == isPrivate else {
        return false
      }

      return tabURL.schemelessAbsoluteDisplayString == url.schemelessAbsoluteDisplayString
    }.first

    return tab
  }

  func getTabForID(_ id: UUID) -> (any TabState)? {
    assert(Thread.isMainThread)
    return allTabs.filter { $0.id == id }.first
  }

  func preserveScreenshot(for tab: some TabState) {
    assert(Thread.isMainThread)
    if isRestoring { return }

    guard let screenshot = tab.screenshot else { return }
    SessionTab.updateScreenshot(tabId: tab.id, screenshot: screenshot)
  }

  @MainActor fileprivate var restoreTabsInternal: (any TabState)? {
    var savedTabs = [SessionTab]()

    if let autocloseTime = Preferences.Debug.autocloseTabsMinutesOverride.value?.minutes
      ?? Preferences.AutoCloseTabsOption(
        rawValue: Preferences.General.autocloseTabs.value
      )?.timeInterval
    {
      // To avoid db problems, we first retrieve fresh tabs(on main thread context)
      // then delete old tabs(background thread context)
      savedTabs = SessionTab.all(noOlderThan: autocloseTime)
      // Auto closed tabs never go through `removeTab`, so sites set to Shred when their last
      // tab closes are left with no open tab here and get Shred by
      // `forgetDataWithPendingShredOnStartup()` once restore completes.
      SessionTab.deleteAll(olderThan: autocloseTime)
    } else {
      savedTabs = SessionTab.all()
    }

    savedTabs = savedTabs.filter({ $0.sessionWindow?.windowId == windowId })
    if savedTabs.isEmpty { return nil }

    // Tabs saved before sync ids existed have 0. Assign one before anything can push the tab.
    let missingSyncTabIDs = savedTabs.reduce(into: [UUID: Int32]()) { ids, savedTab in
      guard !savedTab.isPrivate, savedTab.syncTabId == 0 else { return }
      ids[savedTab.tabId] = syncTabID(isPrivate: false)
    }
    if !missingSyncTabIDs.isEmpty {
      SessionTab.assignSyncTabIds(missingSyncTabIDs)
    }

    /// Cache on if we should shred a given domain.
    var shouldShredDomainCache: [String: Bool] = [:]
    /// Checks if we should shred a Tab
    let shouldShredDomain: (_ tabURL: URL, _ isPrivate: Bool) -> Bool = { url, isPrivate in
      var shouldShredTab = false
      let cacheKey = "\(url.domainURL.absoluteString)\(isPrivate)"
      if let shouldShredDomain = shouldShredDomainCache[cacheKey] {
        shouldShredTab = shouldShredDomain
      } else {
        let profile = isPrivate ? self.profile.offTheRecordProfile : self.profile
        let braveShieldsSettings = BraveShieldsSettingsServiceFactory.get(profile: profile)
        shouldShredTab =
          braveShieldsSettings?.autoShredMode(
            for: url,
            considerAllShieldsOption: true
          ).siteShredLevel.shredOnAppExit ?? false
        shouldShredDomainCache[cacheKey] = shouldShredTab
      }
      return shouldShredTab
    }

    var tabToSelect: (any TabState)?
    for savedTab in savedTabs {
      if !savedTab.isPrivate {
        let assignedSyncTabID =
          savedTab.syncTabId > 0 ? savedTab.syncTabId : (missingSyncTabIDs[savedTab.tabId] ?? 0)
        if assignedSyncTabID > 0 {
          syncTabIDsByTabID[savedTab.tabId] = assignedSyncTabID
        }
      }
      if let tabURL = savedTab.url {
        // Provide an empty request to prevent a new tab from loading the home screen
        let request =
          InternalURL.isValid(url: tabURL)
          ? PrivilegedRequest(url: tabURL) as URLRequest : URLRequest(url: tabURL)

        if FeatureList.kBraveShredFeature.enabled,
          shouldShredDomain(tabURL, savedTab.isPrivate)
        {
          // Delete SessionTab to prevent restore next launch
          SessionTab.delete(tabId: savedTab.tabId)
          // Don't restore this tab, it will be Shred after setup
          continue
        }

        let tab = addTab(
          request,
          flushToDisk: false,
          zombie: true,
          id: savedTab.tabId,
          isPrivate: savedTab.isPrivate
        )

        tab.lastTitle = savedTab.title
        tab.browserData?.setScreenshot(savedTab.screenshot)

        Task { @MainActor in
          tab.browserData?.setScreenshot(savedTab.screenshot)
        }

        // Select the tab if it was selected and matches current mode (private vs regular)
        if savedTab.isSelected && savedTab.isPrivate == privateBrowsingManager.isPrivateBrowsing {
          tabToSelect = tab
        }
      } else {
        let tab = addTab(
          nil,
          flushToDisk: false,
          zombie: true,
          id: savedTab.tabId,
          isPrivate: savedTab.isPrivate
        )

        tab.lastTitle = savedTab.title
        tab.browserData?.setScreenshot(savedTab.screenshot)

        // Select the tab if it was selected and matches current mode (private vs regular)
        if savedTab.isSelected && savedTab.isPrivate == privateBrowsingManager.isPrivateBrowsing {
          tabToSelect = tab
        }
      }
    }

    restoreTabGroups(from: savedTabs)

    if let tabToSelect = tabToSelect ?? tabsForCurrentMode.last {
      // Only tell our delegates that we restored tabs if we actually restored something
      delegates.forEach {
        $0.get()?.tabManagerDidRestoreTabs(self)
      }

      // No tab selection, since this is unfamiliar with launch timings (e.g. compiling blocklists)

      // Must return inside this `if` to potentially return the conditional fallback
      return tabToSelect
    }
    return nil
  }

  func restoreTab(_ tab: some TabState) {
    guard let sessionTab = SessionTab.from(tabId: tab.id) else {
      if let tabURL = tab.visibleURL {
        let request =
          InternalURL.isValid(url: tabURL)
          ? PrivilegedRequest(url: tabURL) as URLRequest : URLRequest(url: tabURL)

        let sessionData = (tab.lastTitle ?? tabURL.absoluteDisplayString, request)

        tab.lastTitle = sessionData.0
        tab.loadRequest(sessionData.1)
      }
      return
    }

    tab.lastTitle = sessionTab.title
    do {
      try tab.restore(using: sessionTab.interactionState)
    } catch {
      // Tab was created with no active webview session data or invalid data.
      // Restore tab data from Core-Data URL, and configure it.
      if let tabURL = sessionTab.url {
        let request =
          InternalURL.isValid(url: tabURL)
          ? PrivilegedRequest(url: tabURL) as URLRequest : URLRequest(url: tabURL)

        tab.lastTitle = tabURL.absoluteDisplayString
        tab.loadRequest(request)
      } else {
        tab.lastTitle = TabManager.aboutBlankBlockedURL.absoluteDisplayString
        tab.loadRequest(URLRequest(url: TabManager.aboutBlankBlockedURL))
      }
    }
  }

  /// Restores all tabs.
  /// Returns the tab that has to be selected after restoration.
  @MainActor var restoreAllTabs: any TabState {
    defer {
      metricsHeartbeat?.fire()
      RunLoop.current.add(metricsHeartbeat!, forMode: .default)
    }

    isRestoring = true
    let tabToSelect = self.restoreTabsInternal
    isRestoring = false

    // Always make sure there is at least one tab.
    let isPrivate =
      privateBrowsingManager.isPrivateBrowsing || Preferences.Privacy.privateBrowsingOnly.value
    return tabToSelect ?? self.addTab(isPrivate: isPrivate)
  }

  func restoreDeletedTabs(_ savedTabs: [any TabState]) {
    isRestoring = true
    for tab in savedTabs {
      allTabs.append(tab)
      for delegate in delegates {
        delegate.get()?.tabManager(self, didAddTab: tab)
      }
    }
    isRestoring = false
  }

  // MARK: - P3A

  private func recordTabCountP3A() {
    // Q7 How many open tabs do you have?
    let count = allTabs.count
    UmaHistogramRecordValueToBucket(
      "Brave.Core.TabCount",
      buckets: [
        .r(0...1),
        .r(2...5),
        .r(6...10),
        .r(11...50),
        .r(51...),
      ],
      value: count
    )
  }

  // MARK: - Recently Closed

  /// Function used to add the tab information to Recently Closed when it is removed
  /// - Parameter tab: The tab which is removed
  func addTabToRecentlyClosed(_ tab: some TabState) {
    if let savedItem = createRecentlyClosedFromActiveTab(tab) {
      RecentlyClosed.insert(savedItem)
    }
  }

  /// Adds a list of tabs that are to be closed to the recently closed list
  func addTabsToRecentlyClosed(_ tabs: [any TabState]) {
    var allRecentlyClosed: [SavedRecentlyClosed] = []

    for tab in tabs {
      if let savedItem = createRecentlyClosedFromActiveTab(tab) {
        allRecentlyClosed.append(savedItem)
      }
    }

    RecentlyClosed.insertAll(allRecentlyClosed)
  }

  /// Function to add all the tabs to recently closed before the list is removed entirely by
  /// Close All Tabs
  func addAllTabsToRecentlyClosed(isActiveTabIncluded: Bool) {
    var tabs = tabs(isPrivate: false)
    if let selectedTab, !selectedTab.isPrivate, !isActiveTabIncluded {
      tabs.removeAll(where: { $0.id == selectedTab.id })
    }
    addTabsToRecentlyClosed(tabs)
  }

  /// Function invoked when a Recently Closed item is selected
  /// This function adss a new tab, populates this tab with necessary information
  /// Also executes restore function on this tab to load History Snapshot to the webview
  /// - Parameter recentlyClosed: Recently Closed item to be processed
  @MainActor func addAndSelectRecentlyClosed(_ recentlyClosed: RecentlyClosed) {
    guard let url = NSURL(idnString: recentlyClosed.url) as? URL ?? URL(string: recentlyClosed.url)
    else { return }

    // The NTP shold be removed if last recently close opened using empty tab
    if let currentTab = selectedTab,
      let currentTabURL = currentTab.visibleURL,
      currentTabURL.isNewTabURL
    {
      removeTab(currentTab)
    }

    let tab = addTab(URLRequest(url: url), isPrivate: false)

    if let interactionState = recentlyClosed.interactionState, !interactionState.isEmpty {
      tab.lastTitle = recentlyClosed.title ?? ""
      // We dont need to handle a failed restore for recently closed because `addTab` above already
      // starts a request for the recently closed tabs last URL
      try? tab.restore(using: interactionState)
    }

    selectTab(tab)
  }

  /// Function used to auto delete outdated Recently Closed Tabs
  func deleteOutdatedRecentlyClosed() {
    // The time interval to remove Recently Closed 3 days
    RecentlyClosed.deleteAll(olderThan: 3.days)
  }

  /// An internal function to create a RecentlyClosed item from a tab
  /// Also handles the backforward list transfer
  /// - Parameter tab: some TabState to be converted to Recently Closed
  /// - Returns: Recently Closed item
  private func createRecentlyClosedFromActiveTab(_ tab: some TabState) -> SavedRecentlyClosed? {
    // Private Tabs can not be added to Recently Closed
    if tab.isPrivate {
      return nil
    }

    guard var recentlyClosedURL = tab.visibleURL ?? SessionTab.from(tabId: tab.id)?.url,
      !recentlyClosedURL.isNewTabURL
    else {
      return nil
    }

    if let internalURL = InternalURL(recentlyClosedURL) {
      // Convert any internal URLs to their real URL for the Recently Closed item
      if let actualURL = internalURL.extractedUrlParam {
        recentlyClosedURL = actualURL
      }
    }

    return SavedRecentlyClosed(
      url: recentlyClosedURL,
      title: tab.displayTitle,
      interactionState: tab.sessionData,
      order: -1
    )
  }
}

// MARK: - TabManagerDelegate optional methods.
extension TabManagerDelegate {
  func tabManager(_ tabManager: TabManager, willAddTab tab: some TabState) {}
  func tabManager(_ tabManager: TabManager, willRemoveTab tab: some TabState) {}
  func tabManagerDidAddTabs(_ tabManager: TabManager) {}
  func tabManagerDidRemoveAllTabs(_ tabManager: TabManager, toast: ButtonToast?) {}
  func tabManagerDidChangeTabGroups(_ tabManager: TabManager) {}
}

// MARK: - Tab Groups

extension TabManager {
  /// The group the tab belongs to, if any
  func tabGroup(for tab: some TabState) -> TabGroup? {
    guard let groupID = groupIDsByTabID[tab.id] else { return nil }
    return tabGroups.first(where: { $0.id == groupID })
  }

  /// The tabs in the group, in tab order
  func tabs(in group: TabGroup) -> [any TabState] {
    allTabs.filter { groupIDsByTabID[$0.id] == group.id }
  }

  /// Whether tabs of the current browsing mode can be grouped. Only regular tabs can be, as they
  /// are the only ones persisted.
  var canGroupTabsForCurrentMode: Bool {
    isTabGroupsEnabled && !privateBrowsingManager.isPrivateBrowsing
      && !Preferences.Privacy.privateBrowsingOnly.value
  }

  /// Creates a group out of the given tabs, moving them out of any group they are in.
  /// - Returns: The new group, or nil if none of the tabs can be grouped.
  @discardableResult
  func createTabGroup(title: String, adding tabs: [any TabState], color: Int16 = 0) -> TabGroup? {
    let tabs = groupableTabs(from: tabs)
    guard !tabs.isEmpty else { return nil }

    let group = TabGroup(id: UUID(), title: title, color: TabGroupColor(storedValue: color))
    tabGroups.append(group)
    let departures = assign(tabs, to: group)
    pushDepartures(departures)
    pushAddedGroup(group)
    SessionTabGroup.create(
      groupId: group.id,
      windowId: windowId,
      title: title,
      tabIds: tabs.map(\.id),
      color: color
    )
    delegates.forEach { $0.get()?.tabManagerDidChangeTabGroups(self) }
    return group
  }

  /// Moves the given tabs into an existing group
  func addTabs(_ tabs: [any TabState], to group: TabGroup) {
    let tabs = groupableTabs(from: tabs)
    guard !tabs.isEmpty, tabGroups.contains(group) else { return }

    let newcomerIDs = Set(tabs.map(\.id)).subtracting(self.tabs(in: group).map(\.id))
    let departures = assign(tabs, to: group)
    pushDepartures(departures)
    for (index, member) in syncMembers(of: group.id).enumerated()
    where newcomerIDs.contains(member.tab.id) {
      pushAddedTab(member, to: group.id, at: index)
    }
    SessionTabGroup.add(tabIds: tabs.map(\.id), toGroup: group.id)
    delegates.forEach { $0.get()?.tabManagerDidChangeTabGroups(self) }
  }

  /// Moves the given tabs into an existing group, right after its last tab.
  /// The group's tile is shown where its first tab is, so a tab from ahead of the group
  /// would otherwise pull the tile back to where that tab was.
  func appendTabs(_ tabs: [any TabState], to group: TabGroup) {
    let tabs = groupableTabs(from: tabs)
    guard !tabs.isEmpty, tabGroups.contains(group) else { return }

    let movedIDs = Set(tabs.map(\.id))
    let remainingTabs = tabsForCurrentMode.filter { !movedIDs.contains($0.id) }
    if let lastIndex = remainingTabs.lastIndex(where: { tabGroup(for: $0) == group }) {
      moveTabs(tabs.map(\.id), toIndex: lastIndex + 1)
    }
    addTabs(tabs, to: group)
  }

  /// Changes the title of the group. An empty title is ignored.
  func renameTabGroup(_ group: TabGroup, to title: String) {
    let title = title.trimmingCharacters(in: .whitespacesAndNewlines)
    guard !title.isEmpty, let index = tabGroups.firstIndex(of: group),
      tabGroups[index].title != title
    else { return }

    tabGroups[index].title = title
    SessionTabGroup.rename(groupId: group.id, title: title)
    TabGroupSyncPush.updateVisualData(
      forGroupID: group.id,
      title: title,
      color: tabGroups[index].color.rawValue,
      collapsed: storedGroupIsCollapsed(group.id)
    )
    delegates.forEach { $0.get()?.tabManagerDidChangeTabGroups(self) }
  }

  /// Changes the color of the group.
  func setTabGroupColor(_ group: TabGroup, to color: TabGroupColor) {
    guard let index = tabGroups.firstIndex(of: group), tabGroups[index].color != color else {
      return
    }

    tabGroups[index].color = color
    SessionTabGroup.setColor(groupId: group.id, color: color.rawValue)
    TabGroupSyncPush.updateVisualData(
      forGroupID: group.id,
      title: tabGroups[index].title,
      color: color.rawValue,
      collapsed: storedGroupIsCollapsed(group.id)
    )
    delegates.forEach { $0.get()?.tabManagerDidChangeTabGroups(self) }
  }

  /// Adds a new tab right after the last tab of the group, and selects it. The tab joins the group
  /// as it's created, so it is never seen outside of it.
  @discardableResult
  @MainActor func addTabAndSelect(in group: TabGroup) -> (any TabState)? {
    guard canGroupTabsForCurrentMode, tabGroups.contains(group) else { return nil }

    let tabID = UUID()
    groupIDsByTabID[tabID] = group.id
    let tab = addTab(afterTab: tabs(in: group).last, id: tabID, isPrivate: false)
    let members = syncMembers(of: group.id)
    if let index = members.firstIndex(where: { $0.tab.id == tab.id }) {
      pushAddedTab(members[index], to: group.id, at: index)
    }
    SessionTabGroup.add(tabIds: [tab.id], toGroup: group.id)
    selectTab(tab)
    delegates.forEach { $0.get()?.tabManagerDidChangeTabGroups(self) }
    return tab
  }

  /// Takes the tabs out of the group, keeping them open. The group goes away if none remain.
  func removeTabs(_ tabs: [any TabState], from group: TabGroup) {
    guard tabGroups.contains(group) else { return }
    let tabs = tabs.filter { groupIDsByTabID[$0.id] == group.id }
    guard !tabs.isEmpty else { return }

    for tab in tabs {
      groupIDsByTabID.removeValue(forKey: tab.id)
    }
    if !groupIDsByTabID.values.contains(group.id) {
      tabGroups.removeAll(where: { $0.id == group.id })
    }
    SessionTabGroup.remove(tabIds: tabs.map(\.id))
    delegates.forEach { $0.get()?.tabManagerDidChangeTabGroups(self) }
  }

  /// Dissolves the group. Its tabs are kept.
  func ungroupTabs(in group: TabGroup) {
    guard tabGroups.contains(group) else { return }

    let groupedTabs = tabs(in: group)
    let members = syncMembers(of: group.id)
    groupIDsByTabID = groupIDsByTabID.filter { $0.value != group.id }
    tabGroups.removeAll(where: { $0.id == group.id })
    for member in members {
      TabGroupSyncPush.removeTab(withSyncTabID: member.syncTabID, groupID: group.id)
    }
    TabGroupSyncPush.removeGroup(with: group.id)
    for tab in groupedTabs {
      updateTabGroupSyncNavigation(for: tab)
    }
    SessionTabGroup.delete(groupId: group.id)
    delegates.forEach { $0.get()?.tabManagerDidChangeTabGroups(self) }
  }

  /// Opens a remote group as unloaded tabs at the end of this window. Writes each tab's sync id.
  @MainActor func openRemoteGroup(
    title: String,
    color: Int16,
    tabs remoteTabs: [TabGroupSyncRemoteTab]
  ) -> UUID? {
    guard canGroupTabsForCurrentMode, !remoteTabs.isEmpty else { return nil }

    var created: [any TabState] = []
    for remote in remoteTabs {
      created.append(addRemoteTab(remote))
    }
    guard let group = createTabGroup(title: title, adding: created, color: color) else {
      created.forEach { removeTab($0) }
      return nil
    }
    return group.id
  }

  /// Applies a remote group's title, color, membership, order, and URLs.
  @MainActor func updateRemoteGroup(
    groupID: UUID,
    title: String,
    color: Int16,
    tabs remoteTabs: [TabGroupSyncRemoteTab]
  ) {
    guard let group = tabGroups.first(where: { $0.id == groupID }) else { return }

    // The color goes first, so that a title change, which reports the group's visual data to sync,
    // does not report the old color back over the remote one.
    if let index = tabGroups.firstIndex(of: group) {
      tabGroups[index].color = TabGroupColor(storedValue: color)
    }
    SessionTabGroup.setColor(groupId: groupID, color: color)
    renameTabGroup(group, to: title)

    var desired: [any TabState] = []
    var claimed = Set<UUID>()
    var needsTab = false
    for remote in remoteTabs {
      if remote.syncTabID > 0,
        let existing = syncMembers(of: groupID).first(where: {
          $0.syncTabID == remote.syncTabID && !claimed.contains($0.tab.id)
        })?.tab
      {
        applyRemoteURL(remote, to: existing)
        remote.syncTabID = syncTabID(for: existing)
        desired.append(existing)
        claimed.insert(existing.id)
        continue
      }
      guard canGroupTabsForCurrentMode else {
        needsTab = true
        continue
      }
      let tab = addRemoteTab(remote)
      addTabs([tab], to: group)
      desired.append(tab)
    }

    // A private window cannot take a new tab. Leave membership alone until it can.
    if !needsTab {
      let keep = Set(desired.map(\.id))
      for tab in tabs(in: group) where !keep.contains(tab.id) {
        removeTab(tab)
      }
      let current = tabs(in: group)
      if current.count == desired.count, Set(current.map(\.id)) == Set(desired.map(\.id)) {
        orderRemoteTabs(desired, in: groupID)
      }
    }
    delegates.forEach { $0.get()?.tabManagerDidChangeTabGroups(self) }
  }

  /// Closes the group's tabs, or keeps them and deletes the group when `ungroup` is set.
  @MainActor func closeRemoteGroup(groupID: UUID, ungroup: Bool) {
    guard let group = tabGroups.first(where: { $0.id == groupID }) else { return }
    if ungroup {
      ungroupTabs(in: group)
      return
    }
    for tab in tabs(in: group) {
      removeTab(tab)
    }
  }

  /// An unloaded tab for a saved row. Reuses `syncTabID` when this window does not already have it.
  @MainActor private func addRemoteTab(_ remote: TabGroupSyncRemoteTab) -> any TabState {
    let tabID = UUID()
    if remote.syncTabID > 0, !syncTabIDsByTabID.values.contains(remote.syncTabID) {
      syncTabIDsByTabID[tabID] = remote.syncTabID
    }
    let url = remote.url ?? TabManager.ntpInteralURL
    let tab = addTab(URLRequest(url: url), zombie: true, id: tabID, isPrivate: false)
    remote.syncTabID = syncTabID(for: tab)
    SessionTab.update(
      tabId: tab.id,
      interactionState: tab.sessionData ?? Data(),
      title: remote.title,
      url: url
    )
    return tab
  }

  /// Navigates the selected tab. Every other tab keeps its web state and stores the new URL.
  @MainActor private func applyRemoteURL(_ remote: TabGroupSyncRemoteTab, to tab: some TabState) {
    guard let url = remote.url else { return }
    if tab.visibleURL != url {
      if tab === selectedTab, tab.isWebViewCreated {
        tab.loadRequest(URLRequest(url: url))
      } else {
        tab.setVirtualURL(url)
      }
    }
    SessionTab.update(
      tabId: tab.id,
      interactionState: tab.sessionData ?? Data(),
      title: remote.title,
      url: url
    )
  }

  /// Places `desired` into the group's current window slots, left to right.
  @MainActor private func orderRemoteTabs(_ desired: [any TabState], in groupID: UUID) {
    guard let group = tabGroups.first(where: { $0.id == groupID }) else { return }
    for index in desired.indices {
      let current = tabs(in: group)
      guard index < current.count, current[index] !== desired[index] else { continue }
      guard
        let target = tabs(isPrivate: false).firstIndex(where: { $0 === current[index] })
      else { continue }
      moveTab(desired[index], toIndex: target)
    }
  }

  /// Drops a closed tab's membership, and its group if it was the last tab. Persisted state is
  /// handled when the `SessionTab` is deleted. A tab that moves to another window leaves its group
  /// through here as well.
  func removeFromTabGroup(_ tab: some TabState) {
    guard let groupID = groupIDsByTabID.removeValue(forKey: tab.id) else { return }
    let groupIsEmpty = !groupIDsByTabID.values.contains(groupID)
    if groupIsEmpty {
      tabGroups.removeAll(where: { $0.id == groupID })
    }
    if let syncTabID = syncTabIDsByTabID[tab.id], syncTabID > 0, !tab.isPrivate {
      TabGroupSyncPush.removeTab(withSyncTabID: syncTabID, groupID: groupID)
    }
    if groupIsEmpty {
      TabGroupSyncPush.removeGroup(with: groupID)
    }
    updateTabGroupSyncNavigation(for: tab)
  }

  /// Rebuilds groups from persisted state. Must be called once the saved tabs are restored.
  func restoreTabGroups(from savedTabs: [SessionTab]) {
    guard isTabGroupsEnabled else { return }
    let restoredTabIDs = Set(allTabs.map(\.id))
    var restoredGroups: [(group: TabGroup, index: Int32)] = []
    for savedTab in savedTabs {
      guard let sessionGroup = savedTab.sessionTabGroup,
        !savedTab.isPrivate,
        restoredTabIDs.contains(savedTab.tabId)
      else { continue }

      if !restoredGroups.contains(where: { $0.group.id == sessionGroup.groupId }) {
        let group = TabGroup(
          id: sessionGroup.groupId,
          title: sessionGroup.title,
          color: TabGroupColor(storedValue: sessionGroup.color)
        )
        restoredGroups.append((group, sessionGroup.index))
      }
      groupIDsByTabID[savedTab.tabId] = sessionGroup.groupId
    }
    tabGroups = restoredGroups.sorted(by: { $0.index < $1.index }).map(\.group)
    // Groups whose tabs were all discarded (e.g. by auto close) shouldn't linger, in any window
    SessionTabGroup.deleteAllEmpty()
  }

  private func groupableTabs(from tabs: [any TabState]) -> [any TabState] {
    guard canGroupTabsForCurrentMode else { return [] }
    return tabs.filter { tab in !tab.isPrivate && allTabs.contains(where: { $0 === tab }) }
  }

  private func assign(
    _ tabs: [any TabState],
    to group: TabGroup
  ) -> [(
    tab: any TabState, groupID: TabGroup.ID
  )] {
    let previousGroupIDs = Set(tabs.compactMap { groupIDsByTabID[$0.id] })
    var departures: [(tab: any TabState, groupID: TabGroup.ID)] = []
    for tab in tabs {
      if let previous = groupIDsByTabID[tab.id], previous != group.id {
        departures.append((tab, previous))
      }
      groupIDsByTabID[tab.id] = group.id
    }
    // A group emptied by moving its tabs out goes away
    let remainingGroupIDs = Set(groupIDsByTabID.values)
    tabGroups.removeAll(where: {
      previousGroupIDs.contains($0.id) && !remainingGroupIDs.contains($0.id)
    })
    for tab in tabs {
      updateTabGroupSyncNavigation(for: tab)
    }
    return departures
  }

  func updateTabGroupSyncNavigation(for tab: some TabState) {
    guard let webView = BraveWebView.from(tab: tab) else { return }
    let syncTabID = syncTabIDsByTabID[tab.id] ?? 0
    if let groupID = groupIDsByTabID[tab.id], syncTabID > 0, !tab.isPrivate {
      webView.setTabGroupID(groupID, syncTabID: syncTabID)
    } else {
      webView.setTabGroupID(nil, syncTabID: 0)
    }
  }

  /// Tabs with a sync id, in window order. Private tabs and `0` are omitted.
  private func syncMembers(of groupID: TabGroup.ID) -> [(tab: any TabState, syncTabID: Int32)] {
    allTabs.compactMap { tab in
      guard groupIDsByTabID[tab.id] == groupID, !tab.isPrivate else { return nil }
      let syncTabID = syncTabIDsByTabID[tab.id] ?? 0
      guard syncTabID > 0 else { return nil }
      return (tab, syncTabID)
    }
  }

  private func storedGroupIsCollapsed(_ groupID: TabGroup.ID) -> Bool {
    SessionTabGroup.all(windowId: windowId).first(where: { $0.groupId == groupID })?.collapsed
      ?? false
  }

  private func pushAddedGroup(_ group: TabGroup) {
    let members = syncMembers(of: group.id)
    guard !members.isEmpty else { return }
    let tabs = members.enumerated().map { index, member in
      TabGroupSyncTab(
        syncTabID: member.syncTabID,
        title: member.tab.displayTitle,
        url: member.tab.visibleURL ?? TabManager.ntpInteralURL,
        index: index
      )
    }
    TabGroupSyncPush.addGroup(
      with: group.id,
      title: group.title,
      color: group.color.rawValue,
      tabs: tabs
    )
  }

  private func pushAddedTab(
    _ member: (tab: any TabState, syncTabID: Int32),
    to groupID: TabGroup.ID,
    at index: Int
  ) {
    TabGroupSyncPush.addTab(
      withSyncTabID: member.syncTabID,
      groupID: groupID,
      title: member.tab.displayTitle,
      url: member.tab.visibleURL ?? TabManager.ntpInteralURL,
      index: index
    )
  }

  /// `RemoveTab` for each tab that left a group, then `RemoveGroup` when that group has no tabs left.
  /// Removing the last tab does not delete the saved group on its own.
  private func pushDepartures(_ departures: [(tab: any TabState, groupID: TabGroup.ID)]) {
    for departure in departures {
      guard let syncTabID = syncTabIDsByTabID[departure.tab.id], syncTabID > 0,
        !departure.tab.isPrivate
      else { continue }
      TabGroupSyncPush.removeTab(withSyncTabID: syncTabID, groupID: departure.groupID)
    }
    let emptied = Set(departures.map(\.groupID)).filter { groupID in
      !groupIDsByTabID.values.contains(groupID)
    }
    for groupID in emptied {
      TabGroupSyncPush.removeGroup(with: groupID)
    }
  }

  private func syncedGroupOrders(containing tabs: [any TabState]) -> [TabGroup.ID: [Int32]] {
    var orders: [TabGroup.ID: [Int32]] = [:]
    for tab in tabs {
      guard let groupID = groupIDsByTabID[tab.id], orders[groupID] == nil else { continue }
      orders[groupID] = syncMembers(of: groupID).map(\.syncTabID)
    }
    return orders
  }

  private func pushGroupReorders(from previousOrders: [TabGroup.ID: [Int32]]) {
    for (groupID, before) in previousOrders {
      let after = syncMembers(of: groupID).map(\.syncTabID)
      guard before.count == after.count, before != after else { continue }
      var current = before
      for index in after.indices {
        if current[index] == after[index] { continue }
        let syncTabID = after[index]
        guard let from = current.firstIndex(of: syncTabID) else { continue }
        current.remove(at: from)
        current.insert(syncTabID, at: index)
        TabGroupSyncPush.moveTab(withSyncTabID: syncTabID, groupID: groupID, to: index)
      }
    }
  }
}

extension TabManager: PreferencesObserver {
  func preferencesDidChange(for key: String) {
    switch key {
    case Preferences.Chromium.syncOpenTabsEnabled.key:
      if Preferences.Chromium.syncOpenTabsEnabled.value {
        addRegularTabsToSyncChain()
      }
    default:
      break
    }
  }
}

extension TabManager: NSFetchedResultsControllerDelegate {
  func controller(
    _ controller: NSFetchedResultsController<NSFetchRequestResult>,
    didChange anObject: Any,
    at indexPath: IndexPath?,
    for type: NSFetchedResultsChangeType,
    newIndexPath: IndexPath?
  ) {
    if let domain = anObject as? Domain, let domainURL = domain.url {
      // if `wallet_permittedAccounts` changes on a `Domain` from
      // wallet settings / manage web3 site connections, we need to
      // fire `accountsChanged` event on open tabs for this `Domain`
      let tabsForDomain = self.allTabs.filter {
        $0.lastCommittedURL.flatMap { URLOrigin(url: $0).serialized }?.caseInsensitiveCompare(
          domainURL
        )
          == .orderedSame
      }
      tabsForDomain.forEach { tab in
        Task { @MainActor in
          guard let keyringService = BraveWallet.KeyringServiceFactory.get(profile: tab.profile)
          else {
            return
          }
          let allAccounts = await keyringService.allAccounts()
          // iOS does not have `HostContentSettingsMap`, so we must
          // implement `SolanaProviderImpl::OnContentSettingChanged`
          if let selectedSolAccount = allAccounts.solDappSelectedAccount,
            tab.wallet?.isAccountAllowed(.sol, account: selectedSolAccount.address) == false
          {  // user revoked access
            tab.wallet?.walletSolProvider?.disconnect()
          }

          let ethAccountAddresses = allAccounts.accounts.filter { $0.coin == .eth }.map(\.address)
          let allowedEthAccountAddresses =
            tab.wallet?.getAllowedAccounts(.eth, accounts: ethAccountAddresses) ?? []
          tab.wallet?.accountsChangedEvent(accounts: Array(allowedEthAccountAddresses))
        }
      }
    }
  }
}

extension WKWebViewConfiguration {
  /// Updates a WebKit configuration with Brave's defaults and preferences that can't be done
  /// from inside Chromium's `WKWebViewConfigurationProvider::ResetWithWebViewConfiguration`
  func prepareBraveConfiguration() {
    upgradeKnownHostsToHTTPS = Preferences.Shields.httpsUpgradeLevel.isEnabled
    preferences.isFraudulentWebsiteWarningEnabled = Preferences.Shields.googleSafeBrowsing.value

    if FeatureList.kWebKitAdvancedPrivacyProtections.enabled {
      let senderKeyPath = String(format: "_setNetw%@rityEnabled:", "orkConnectionInteg")
      let selector = Selector(senderKeyPath)
      if defaultWebpagePreferences.responds(to: selector) {
        defaultWebpagePreferences.perform(selector, with: true)
      }
    }

    if urlSchemeHandler(forURLScheme: InternalURL.scheme) == nil {
      setURLSchemeHandler(
        InternalSchemeHandler(),
        forURLScheme: InternalURL.scheme
      )
    }
  }
}

extension WKWebsiteDataStore {
  @MainActor fileprivate func deleteDataRecords(forDomain domain: String) async {
    await deleteDataRecords(forDomains: Set([domain]))
  }

  @MainActor fileprivate func deleteDataRecords(forDomains domains: Set<String>) async {
    let records = await dataRecords(
      ofTypes: WKWebsiteDataStore.allWebsiteDataTypesIncludingPrivate()
    )
    let websiteRecords = records.filter { record in
      domains.contains(record.displayName)
    }

    await removeData(
      ofTypes: WKWebsiteDataStore.allWebsiteDataTypesIncludingPrivate(),
      for: websiteRecords
    )
  }

  /// This includes all public types from `WKWebsiteDataStore.allWebsiteDataTypes` as well as private data types.
  public static func allWebsiteDataTypesIncludingPrivate() -> Set<String> {
    // https://github.com/WebKit/WebKit/blob/b66e4895df40202b14bb20fb47444c3e0a3c164e/Source/WebKit/UIProcess/API/Cocoa/WKWebsiteDataRecordPrivate.h
    var types = WKWebsiteDataStore.allWebsiteDataTypes()
    types.insert("_WKWebsiteDataTypeHSTSCache")
    types.insert("_WKWebsiteDataTypeResourceLoadStatistics")
    types.insert("_WKWebsiteDataTypeCredentials")
    types.insert("_WKWebsiteDataTypeAdClickAttributions")
    types.insert("_WKWebsiteDataTypePrivateClickMeasurements")
    types.insert("_WKWebsiteDataTypeAlternativeServices")
    return types
  }
}
