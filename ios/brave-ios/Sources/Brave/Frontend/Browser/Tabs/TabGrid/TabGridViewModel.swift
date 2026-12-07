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
  private var tabs: [any TabState] = []
  private(set) var items: [TabGridItem] = []
  /// The groups of the current browsing mode, in the order they appear in the grid
  private(set) var tabGroups: [TabGroup] = []
  /// How many tabs the grid shows, including the ones inside groups
  var tabCount: Int { tabs.count }
  private(set) var openGroupID: TabGroup.ID?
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
    self._isPrivateBrowsing = tabManager.privateBrowsingManager.isPrivateBrowsing
    updateTabs()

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
    moveTabs(tabsToMove, toItemIndex: itemIndex, among: items)
  }

  /// Moves tabs of the open group into the post-move slot among the group's tabs
  func moveTabsInOpenGroup(_ tabsToMove: [TabState.ID], toIndex index: Int) {
    moveTabs(
      tabsToMove,
      toItemIndex: index,
      among: openGroupItem?.tabs.map { TabGridItem.tab($0) } ?? []
    )
  }

  private func moveTabs(
    _ tabsToMove: [TabState.ID],
    toItemIndex itemIndex: Int,
    among items: [TabGridItem]
  ) {
    let moved = Set(tabsToMove)
    let remainingItems = items.filter { item in
      !item.tabs.allSatisfy { moved.contains($0.id) }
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

  func addTabs(_ tabIDs: Set<TabState.ID>, to group: TabGroup) {
    withAnimation {
      tabManager.addTabs(currentModeTabs(with: tabIDs), to: group)
    }
  }

  /// Whether the group takes in the dragged tab, or the tabs of the dragged group, when dropped on it
  func canDrop(_ item: TabGridItem.ID, onto group: TabGroup) -> Bool {
    guard canGroupTabs, tabGroups.contains(group) else { return false }
    switch item {
    case .tab(let tabID):
      return currentModeTabs(with: [tabID]).contains(where: {
        tabManager.tabGroup(for: $0) != group
      })
    case .group(let groupID):
      return groupID != group.id && tabGroups.contains(where: { $0.id == groupID })
    }
  }

  /// Moves the dragged tab, or every tab of the dragged group, into the group. An emptied group
  /// goes away.
  func drop(_ item: TabGridItem.ID, onto group: TabGroup) {
    guard canDrop(item, onto: group) else { return }
    let tabs: [any TabState]
    switch item {
    case .tab(let tabID):
      tabs = currentModeTabs(with: [tabID])
    case .group(let groupID):
      tabs = tabGroups.first(where: { $0.id == groupID }).map(tabManager.tabs(in:)) ?? []
    }
    withAnimation {
      tabManager.appendTabs(tabs, to: group)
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
      openGroupID = group.id
      pendingGroup = (group, tabIDs, sourceGroup?.id)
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
    }
  }

  /// Closes the new group without creating it, going back to the group its tabs were in when it
  /// still exists
  func discardPendingGroup() {
    guard let pendingGroup, openGroupID == pendingGroup.group.id else { return }
    withAnimation {
      self.pendingGroup = nil
      if let sourceGroupID = pendingGroup.sourceGroupID,
        tabGroups.contains(where: { $0.id == sourceGroupID })
      {
        openGroupID = sourceGroupID
      } else {
        openGroupID = nil
      }
    }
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

  /// The tabs the items stand for, where a group stands for every tab in it
  func tabIDs(in itemIDs: Set<TabGridItem.ID>) -> Set<TabState.ID> {
    var ids: Set<TabState.ID> = []
    for itemID in itemIDs {
      switch itemID {
      case .tab(let id):
        ids.insert(id)
      case .group(let groupID):
        if let group = tabGroups.first(where: { $0.id == groupID }) {
          ids.formUnion(tabManager.tabs(in: group).map(\.id))
        }
      }
    }
    return ids
  }

  /// The open group with its tabs, while it is in the grid
  var openGroupItem: TabGridItem? {
    guard let openGroupID else { return nil }
    if let pendingGroup, pendingGroup.group.id == openGroupID {
      let groupTabs = tabs.filter { pendingGroup.tabIDs.contains($0.id) }
      return groupTabs.isEmpty ? nil : .group(pendingGroup.group, tabs: groupTabs)
    }
    return items.first(where: { $0.id == .group(openGroupID) })
  }

  func showGroup(_ group: TabGroup) {
    withAnimation {
      pendingGroup = nil
      openGroupID = group.id
    }
  }

  func closeOpenGroup() {
    pendingGroup = nil
    openGroupID = nil
  }

  /// Opens the group of the selected tab. A tab in a group is reached through its group, so the
  /// tray shows it there, also when the tab was selected before the tray was first opened, such as
  /// on launch.
  private func restoreOpenGroup() {
    guard !isPrivateBrowsing,
      let selectedTab = tabManager.selectedTab,
      let group = tabManager.tabGroup(for: selectedTab)
    else { return }
    openGroupID = group.id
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
    let allItems = makeItems(for: query == nil ? tabs : tabManager.tabsForCurrentMode)
    tabGroups = allItems.compactMap { item in
      if case .group(let group, _) = item { group } else { nil }
    }
    // Search results are shown flat so that matches inside a group remain visible
    items = query == nil ? allItems : tabs.map { TabGridItem.tab($0) }
    // The group is gone, e.g. its last tab was closed or it was ungrouped
    if let openGroupID {
      let isGone =
        if let pendingGroup, pendingGroup.group.id == openGroupID {
          !tabs.contains(where: { pendingGroup.tabIDs.contains($0.id) })
        } else {
          !tabManager.tabGroups.contains(where: { $0.id == openGroupID })
        }
      if isGone {
        closeOpenGroup()
      }
    }
  }

  /// Arranges the tabs for display. Each group is shown once, where its first tab is.
  private func makeItems(for tabs: [any TabState]) -> [TabGridItem] {
    let tabsWithGroups = tabs.map { (tab: $0, group: tabManager.tabGroup(for: $0)) }
    var tabsByGroupID: [TabGroup.ID: [any TabState]] = [:]
    for (tab, group) in tabsWithGroups {
      if let group {
        tabsByGroupID[group.id, default: []].append(tab)
      }
    }
    return tabsWithGroups.compactMap { tab, group in
      guard let group else { return .tab(tab) }
      // Only the group's first tab stands for it
      guard let groupTabs = tabsByGroupID[group.id], groupTabs.first?.id == tab.id else {
        return nil
      }
      return .group(group, tabs: groupTabs)
    }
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
