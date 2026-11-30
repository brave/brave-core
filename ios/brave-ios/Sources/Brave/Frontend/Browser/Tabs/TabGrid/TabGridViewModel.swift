// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveStrings
import Combine
import Data
import LocalAuthentication
import Preferences
import Shared
import SwiftUI
import Web

@MainActor
@Observable
class TabGridViewModel {
  private var _isPrivateBrowsing: Bool = false
  private(set) var tabs: [any TabState] = []
  private(set) var items: [TabGridItem] = []
  private(set) var openGroup: TabGroup?
  private(set) var openGroupTitle = ""
  private(set) var openGroupItems: [TabGridItem] = []
  private(set) var openGroupSourceFrame: CGRect?
  @ObservationIgnored
  weak var openGroupContainerView: TabGridContainerView?
  private(set) var isOpenGroupRestored = false
  private var isNamingOpenGroup = false
  /// A new group that is open for naming. It is only created once named, so until then its tabs
  /// stay where they were.
  private var pendingGroup:
    (group: TabGroup, tabIDs: Set<TabState.ID>, sourceGroupID: TabGroup.ID?)?
  private(set) var isPrivateTabsLocked: Bool = false
  var onModeSwitchComplete: (() -> Void)?
  private(set) var isSceneActive: Bool = true

  var isPrivateBrowsing: Bool {
    get {
      _isPrivateBrowsing
    }
    set {
      if _isPrivateBrowsing == newValue { return }
      let oldValue = _isPrivateBrowsing
      browsingModeWillSwitch(to: newValue)
      _isPrivateBrowsing = newValue
      browsingModeDidSwitch(from: oldValue)
    }
  }

  var isSearching: Bool = false {
    didSet {
      if isSearching {
        // Search results are flat, so there is no group to show
        closeOpenGroup()
      }
      if !isSearching {
        searchQuery = ""
        updateTabs()
      }
    }
  }

  var searchQuery: String = "" {
    didSet {
      // Avoid updating tabs if the search query hasn't changed
      if oldValue == searchQuery { return }
      if isSearching {
        withAnimation {
          updateTabs()
        }
      }
    }
  }

  @ObservationIgnored
  private var cancellables: Set<AnyCancellable> = []
  private let tabManager: TabManager
  @ObservationIgnored
  private var tabManagerObserver: TabManagerObserver?
  @ObservationIgnored
  private var isPrivateTabsUnlockedThisSession: Bool = false

  // Dependencies
  @ObservationIgnored
  private(set) weak var toolbarUrlActionsDelegate: ToolbarUrlActionsDelegate?
  let historyModel: HistoryModel?
  let openTabsModel: OpenTabsModel?
  let profileController: BraveProfileController?
  let windowProtection: WindowProtection?

  init(
    tabManager: TabManager,
    historyModel: HistoryModel?,
    openTabsModel: OpenTabsModel?,
    toolbarUrlActionsDelegate: ToolbarUrlActionsDelegate?,
    profileController: BraveProfileController?,
    windowProtection: WindowProtection?
  ) {
    self.tabManager = tabManager
    self.historyModel = historyModel
    self.openTabsModel = openTabsModel
    self.toolbarUrlActionsDelegate = toolbarUrlActionsDelegate
    self.profileController = profileController
    self.windowProtection = windowProtection
    self.tabs = tabManager.tabsForCurrentMode
    self._isPrivateBrowsing = tabManager.privateBrowsingManager.isPrivateBrowsing
    self.items = TabGridItem.items(for: tabs, using: tabManager)

    setUpObservations()
    restoreOpenGroup()
  }

  deinit {
    if let observer = tabManagerObserver {
      tabManager.removeDelegate(observer)
    }
  }

  func addTab() {
    withAnimation {
      _ = tabManager.addTabAndSelect(isPrivate: isPrivateBrowsing)
    }
  }

  var regularTabCount: Int {
    tabManager.tabsCountForMode(isPrivate: false)
  }

  var selectedTab: (any TabState)? {
    tabManager.selectedTab
  }

  /// Names the current tab when it belongs to a group. The group tile is what the grid highlights,
  /// and the shred menu has to say which tab it shreds.
  var shredSelectedTabMenuTitle: String {
    guard let tab = tabManager.selectedTab, tabManager.tabGroup(for: tab) != nil else {
      return Strings.TabGrid.shredSelectedTabButtonTitle
    }
    let name = tab.title?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
    guard !name.isEmpty else { return Strings.TabGrid.shredSelectedTabButtonTitle }
    return String.localizedStringWithFormat(Strings.TabGrid.shredNamedTabMenuTitle, name)
  }

  var hasRecentlyClosedTabs: Bool {
    !isPrivateBrowsing && RecentlyClosed.first() != nil
  }

  func addAndSelectRecentlyClosedTab() {
    guard let recentlyClosed = RecentlyClosed.first() else { return }
    withAnimation {
      tabManager.addAndSelectRecentlyClosed(recentlyClosed)
      RecentlyClosed.remove(with: recentlyClosed.url)
    }
  }

  func closeSelectedTab() {
    guard let tab = tabManager.selectedTab else { return }
    closeTab(tab)
  }

  func closeTab(_ tab: any TabState) {
    withAnimation {
      tabManager.addTabToRecentlyClosed(tab)
      tabManager.removeTab(tab)
    }
  }

  func closeTabs(_ tabIDs: Set<TabState.ID>) {
    let tabs = tabIDs.compactMap { tabManager[$0] }
    withAnimation {
      tabManager.addTabsToRecentlyClosed(tabs)
      tabManager.removeTabs(tabs)
    }
  }

  func closeOtherTabs(_ tabIDs: Set<TabState.ID>) {
    let tabs = tabManager.tabsForCurrentMode.filter({ !tabIDs.contains($0.id) })
    withAnimation {
      tabManager.addTabsToRecentlyClosed(tabs)
      tabManager.removeTabs(tabs)
    }
  }

  func closeAllTabs() {
    withAnimation {
      if !isPrivateBrowsing {
        tabManager.addAllTabsToRecentlyClosed(isActiveTabIncluded: true)
      }
      tabManager.removeAllTabsForPrivateMode(isPrivate: isPrivateBrowsing)
    }
  }

  var isShredMenuVisible: Bool {
    isSelectedTabShredAvailable
      || tabManager.tabsForCurrentMode.contains(where: {
        $0.lastCommittedURL?.isShredAvailable == true
      })
  }

  var isSelectedTabShredAvailable: Bool {
    guard let selectedTab = tabManager.selectedTab,
      selectedTab.isPrivate == isPrivateBrowsing
    else { return false }
    return selectedTab.lastCommittedURL?.isShredAvailable == true
  }

  func isShredAvailableForSelectedTabs(_ tabs: Set<TabState.ID>) -> Bool {
    let tabs = tabs.map({ tabManager[$0] })
    return tabs.contains(where: { $0?.lastCommittedURL?.isShredAvailable == true })
  }

  func shredSelectedTab() {
    guard let tab = tabManager.selectedTab, let url = tab.lastCommittedURL else { return }
    tabManager.shredData(for: url, in: tab)
  }

  func shredSelectedTabs(_ tabs: Set<TabState.ID>) -> Set<TabState.ID> {
    return tabManager.shredDataForTabs(tabs.compactMap({ tabManager[$0] }))
  }

  func shredAllTabs() {
    tabManager.shredAllTabsForCurrentMode()
  }

  func selectTab(_ tab: any TabState) {
    withAnimation {
      tabManager.selectTab(tab)
    }
  }

  /// Moves tabs into the post-move item slot. The dragged tabs are taken out of the grid first, and
  /// the slot is read against what remains. A slot on a group inserts before that group's first tab.
  /// A slot past the last remaining item appends after it.
  func moveTabs(_ tabsToMove: [TabState.ID], toItemIndex itemIndex: Int) {
    let moved = Set(tabsToMove)
    let remainingItems = items.filter { item in
      guard case .tab(let tab) = item else { return true }
      return !moved.contains(tab.id)
    }
    let modeTabs = tabManager.tabsForCurrentMode
    // `moveTabs` inserts after the dragged tabs have been removed.
    let movedBefore = { (index: Int) in
      modeTabs[..<index].filter { moved.contains($0.id) }.count
    }
    let destination: Int
    if let item = remainingItems[safe: itemIndex],
      let firstTab = item.tabs.first,
      let targetIndex = modeTabs.firstIndex(where: { $0 === firstTab })
    {
      destination = targetIndex - movedBefore(targetIndex)
    } else if let lastTab = remainingItems.last?.tabs.last,
      let targetIndex = modeTabs.firstIndex(where: { $0 === lastTab })
    {
      destination = targetIndex + 1 - movedBefore(targetIndex + 1)
    } else {
      destination = modeTabs.count
    }
    tabManager.moveTabs(tabsToMove, toIndex: destination)
    updateTabs()
  }

  // MARK: - Tab Groups

  /// Whether tabs can be added to groups in the current browsing mode
  var canGroupTabs: Bool {
    tabManager.canGroupTabsForCurrentMode
  }

  var tabGroups: [TabGroup] {
    tabManager.tabGroups
  }

  func addTabs(_ tabIDs: Set<TabState.ID>, to group: TabGroup) {
    withAnimation {
      tabManager.addTabs(currentModeTabs(with: tabIDs), to: group)
    }
  }

  /// Opens a new group of the tabs for the user to name. Nothing is created until it is named.
  /// - Parameter sourceGroup: The open group the tabs are moved out of, which is reopened if the
  ///   new group is discarded
  /// - Returns: Whether the new group was opened
  @discardableResult
  func startNewGroup(adding tabIDs: Set<TabState.ID>, from sourceGroup: TabGroup? = nil) -> Bool {
    guard canGroupTabs, !currentModeTabs(with: tabIDs).isEmpty else { return false }
    let group = TabGroup(id: UUID(), title: "")
    withAnimation {
      pendingGroup = (group, tabIDs, sourceGroup?.id)
      isNamingOpenGroup = true
      isOpenGroupRestored = false
      openGroupSourceFrame = nil
      openGroup = group
      updateOpenGroupItems()
    }
    return true
  }

  /// The new group that has not been named yet
  var pendingGroupID: TabGroup.ID? {
    pendingGroup?.group.id
  }

  /// Whether the group is a new one that has not been named yet
  func isPendingGroup(_ group: TabGroup) -> Bool {
    pendingGroupID == group.id
  }

  /// Creates the new group with the name, keeping it open
  func createPendingGroup(named title: String) {
    let title = title.trimmingCharacters(in: .whitespacesAndNewlines)
    guard let pendingGroup, !title.isEmpty else { return }
    let group = withAnimation {
      tabManager.createTabGroup(
        id: pendingGroup.group.id,
        title: title,
        adding: currentModeTabs(with: pendingGroup.tabIDs)
      )
    }
    self.pendingGroup = nil
    if group == nil {
      closeOpenGroup()
    } else {
      updateOpenGroupItems()
    }
  }

  /// Closes the new group without creating it, going back to the group its tabs were in when it
  /// still exists
  func discardPendingGroup() {
    guard let pendingGroup, openGroup?.id == pendingGroup.group.id else { return }
    withAnimation {
      self.pendingGroup = nil
      if let sourceGroupID = pendingGroup.sourceGroupID,
        let sourceGroup = tabGroups.first(where: { $0.id == sourceGroupID })
      {
        showGroup(sourceGroup)
      } else {
        closeOpenGroup()
      }
    }
  }

  /// Whether the open group was just created and should be named. Reading this resets it.
  func consumeNamingRequest() -> Bool {
    defer { isNamingOpenGroup = false }
    return isNamingOpenGroup
  }

  func ungroup(_ group: TabGroup) {
    withAnimation {
      tabManager.ungroupTabs(in: group)
    }
  }

  /// Takes the tabs out of the group, keeping them open
  func removeFromGroup(_ tabIDs: Set<TabState.ID>, group: TabGroup) {
    withAnimation {
      tabManager.ungroupTabs(currentModeTabs(with: tabIDs), from: group)
    }
  }

  func renameGroup(_ group: TabGroup, to title: String) {
    tabManager.renameTabGroup(group, to: title)
  }

  /// Adds a new tab to the end of the group and selects it
  func addTab(in group: TabGroup) {
    withAnimation {
      _ = tabManager.addTabAndSelect(in: group)
    }
  }

  /// Whether closing the group's tabs leaves no tab in the current browsing mode. This is
  /// independent of any search, which only filters what is shown.
  func closesAllTabs(in group: TabGroup) -> Bool {
    tabManager.tabs(in: group).count == tabManager.tabsForCurrentMode.count
  }

  /// Closes every tab in the group, which removes the group
  func closeTabs(in group: TabGroup) {
    closeTabs(Set(tabManager.tabs(in: group).map(\.id)))
  }

  /// Returns the IDs in `tabs` plus the IDs of every tab inside the groups in `groups`. Used to
  /// expand an edit-mode selection that includes whole groups.
  func tabIDs(in groups: Set<TabGroup.ID>, plus tabs: Set<TabState.ID>) -> Set<TabState.ID> {
    var ids = tabs
    for group in tabGroups where groups.contains(group.id) {
      ids.formUnion(tabManager.tabs(in: group).map(\.id))
    }
    return ids
  }

  func showGroup(_ group: TabGroup, from sourceFrame: CGRect? = nil) {
    pendingGroup = nil
    isOpenGroupRestored = false
    openGroupSourceFrame = sourceFrame
    openGroup = group
    updateOpenGroupItems()
  }

  func closeOpenGroup() {
    isNamingOpenGroup = false
    pendingGroup = nil
    openGroupSourceFrame = nil
    isOpenGroupRestored = false
    openGroup = nil
    openGroupTitle = ""
    openGroupItems = []
  }

  /// Opens the group of the selected tab. A tab in a group is reached through its group, so the
  /// tray shows it there, also when the tab was selected before the tray was first opened, such as
  /// on launch.
  private func restoreOpenGroup() {
    guard !isPrivateBrowsing,
      let selectedTab = tabManager.selectedTab,
      let group = tabManager.tabGroup(for: selectedTab)
    else { return }
    isOpenGroupRestored = true
    openGroup = group
    updateOpenGroupItems()
  }

  private func updateOpenGroupItems() {
    guard let group = openGroup else { return }
    if let pendingGroup, pendingGroup.group.id == group.id {
      let groupTabs = tabs.filter { pendingGroup.tabIDs.contains($0.id) }
      guard !groupTabs.isEmpty else {
        // The tabs are gone, e.g. they were closed
        closeOpenGroup()
        return
      }
      openGroupTitle = ""
      openGroupItems = groupTabs.map { TabGridItem.tab($0) }
      return
    }
    guard let currentGroup = tabManager.tabGroups.first(where: { $0 == group }) else {
      // The group is gone, e.g. its last tab was closed or it was ungrouped
      closeOpenGroup()
      return
    }
    // Pick up a new title
    openGroup = currentGroup
    openGroupTitle = currentGroup.title
    openGroupItems = tabManager.tabs(in: currentGroup).map { TabGridItem.tab($0) }
  }

  /// The given tabs in tab order
  private func currentModeTabs(with tabIDs: Set<TabState.ID>) -> [any TabState] {
    tabManager.tabsForCurrentMode.filter { tabIDs.contains($0.id) }
  }

  func presentPrivateModeUnlock() {
    windowProtection?.isCancellable = true
    windowProtection?.presentAuthenticationForViewController(
      determineLockWithPasscode: false,
      viewType: .tabTray
    ) {
      [weak self] success, error in
      guard let self else { return }
      handleAuthenticationResult(success: success, error: error)
    }
  }

  private func persistPrivateTabs() {
    tabManager.saveAllTabs()
  }

  private func unpersistPrivateTabs() {
    if isPrivateBrowsing {
      // Since this change is happening inside tab grid, while private browsing, we dont actually
      // want to remove the tabs. If the user leaves private browsing they will be removed later
      SessionTab.deleteAll(tabIds: tabManager.allTabs.filter(\.isPrivate).map(\.id))
    } else {
      // Theoretically this shouldn't happen since the settings that change this pref are only
      // accessible when in private mode, but just in case we'll perform the regular mode wipe too
      tabManager.removeAllTabsForPrivateMode(isPrivate: true, isActiveTabIncluded: true)
    }
  }

  // MARK -

  private func updateTabs() {
    let query = isSearching && !searchQuery.isEmpty ? searchQuery : nil
    tabs = tabManager.tabsForCurrentMode(for: query)
    // Search results are shown flat so that matches inside a group remain visible
    items =
      query != nil
      ? tabs.map { TabGridItem.tab($0) } : TabGridItem.items(for: tabs, using: tabManager)
    updateOpenGroupItems()
  }

  private func handleAuthenticationResult(success: Bool, error: LAError.Code?) {
    if success || (!success && error == .passcodeNotSet) {
      isPrivateTabsLocked = false
      isPrivateTabsUnlockedThisSession = true
      withAnimation {
        if isPrivateBrowsing {
          // Continue the switch to update the view model
          browsingModeDidSwitch(from: false)
        } else {
          // Handle a flow where the user cancels initial auth which would revert the user back
          // to normal mode, but then eventually auths successfully
          isPrivateBrowsing = true
        }
      }
    } else {
      isPrivateBrowsing = false
    }
  }

  private func browsingModeWillSwitch(to newValue: Bool) {
    // Groups only exist in regular browsing
    closeOpenGroup()
    // Record the selected index before mode navigation
    if !newValue {
      tabManager.privateTabSelectedIndex =
        Preferences.Privacy.persistentPrivateBrowsing.value ? tabManager.selectedIndex : 0
    } else {
      tabManager.normalTabSelectedIndex = tabManager.selectedIndex
    }
    tabManager.willSwitchTabMode(leavingPBM: !newValue)

    isPrivateTabsLocked =
      !isPrivateTabsUnlockedThisSession && Preferences.Privacy.privateBrowsingLock.value && newValue
    if isPrivateTabsLocked {
      presentPrivateModeUnlock()
    }
  }

  private func browsingModeDidSwitch(from oldValue: Bool) {
    tabManager.privateBrowsingManager.isPrivateBrowsing = isPrivateBrowsing
    if isPrivateTabsLocked {
      tabs = []
      items = []
      return
    }

    updateTabs()

    let indexToSelect: Int? =
      isPrivateBrowsing ? tabManager.privateTabSelectedIndex : tabManager.normalTabSelectedIndex
    let tabToSelect = indexToSelect.flatMap { tabManager.allTabs[safe: $0] }
    if isPrivateBrowsing {
      if Preferences.Privacy.persistentPrivateBrowsing.value, let tabToSelect {
        tabManager.selectTab(tabToSelect)
      }
    } else {
      if tabManager.tabsForCurrentMode.isEmpty {
        tabManager.addTabAndSelect(isPrivate: false)
      } else {
        tabManager.selectTab(tabToSelect)
      }
    }

    // If by the time we switch to a new mode there is still no selected tab, simply select the
    // last tab in the list for that mode
    if tabs.first(where: \.isVisible) == nil, let tab = tabs.last {
      tabManager.selectTab(tab)
    }

    // Trigger scroll after ALL tab selection is complete
    Task {
      self.onModeSwitchComplete?()
    }
  }

  private func setUpObservations() {
    tabManager.privateBrowsingManager.$isPrivateBrowsing
      .dropFirst()
      .removeDuplicates()
      .receive(on: RunLoop.main)
      .sink { [weak self] value in
        guard let self else { return }
        _isPrivateBrowsing = value
      }.store(in: &cancellables)

    let observer = TabManagerObserver { [weak self] in
      guard let self else { return }
      self.updateTabs()
    }
    tabManagerObserver = observer

    tabManager.addDelegate(observer)

    windowProtection?
      .cancelPressed
      .sink { [weak self] in
        self?.handleAuthenticationResult(success: false, error: nil)
      }
      .store(in: &cancellables)

    windowProtection?
      .finalizedAuthentication
      .sink { [weak self] success, type in
        guard type == .tabTray else { return }
        self?.handleAuthenticationResult(success: success, error: nil)
      }
      .store(in: &cancellables)

    Preferences.Privacy.persistentPrivateBrowsing.$value
      .receive(on: RunLoop.main)
      .sink { [weak self] newValue in
        guard let self else { return }
        if newValue {
          persistPrivateTabs()
        } else {
          unpersistPrivateTabs()
        }
      }
      .store(in: &cancellables)

    let willDeactivate = NotificationCenter.default.addObserver(
      forName: UIScene.willDeactivateNotification,
      object: nil,
      queue: .main
    ) { [weak self] _ in
      guard let self else { return }
      MainActor.assumeIsolated {
        self.isSceneActive = false
      }
    }

    let didActivate = NotificationCenter.default.addObserver(
      forName: UIScene.didActivateNotification,
      object: nil,
      queue: .main
    ) { [weak self] _ in
      guard let self else { return }
      MainActor.assumeIsolated {
        self.isSceneActive = true
      }
    }

    cancellables.formUnion([
      .init { _ = willDeactivate },
      .init { _ = didActivate },
    ])
  }

  private class TabManagerObserver: NSObject, TabManagerDelegate {
    var notify: () -> Void

    init(notify: @escaping () -> Void) {
      self.notify = notify
    }

    func tabManager(_ tabManager: TabManager, didAddTab tab: some TabState) {
      notify()
    }

    func tabManager(_ tabManager: TabManager, didRemoveTab tab: some TabState) {
      notify()
    }

    func tabManager(
      _ tabManager: TabManager,
      didSelectedTabChange selected: (any Web.TabState)?,
      previous: (any Web.TabState)?
    ) {
      notify()
    }

    func tabManagerDidRestoreTabs(_ tabManager: TabManager) {
      notify()
    }

    func tabManagerDidChangeTabGroups(_ tabManager: TabManager) {
      notify()
    }
  }
}
