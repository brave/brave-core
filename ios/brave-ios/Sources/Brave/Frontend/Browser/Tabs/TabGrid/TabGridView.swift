// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShared
import BraveStrings
import BraveUI
import DesignSystem
import Foundation
import LocalAuthentication
import Lottie
import Preferences
import SnapKit
import Strings
import SwiftUI
import UIKit
import Web

class TabGridHostingController: UIHostingController<TabGridView> {
  let tabManager: TabManager
  let containerView: TabGridContainerView
  let openGroupGrid = TabGroupGridReference()

  init(
    tabManager: TabManager,
    historyModel: HistoryModel?,
    openTabsModel: OpenTabsModel?,
    toolbarUrlActionsDelegate: ToolbarUrlActionsDelegate?,
    profileController: BraveProfileController?,
    windowProtection: WindowProtection?,
    didAddTab: @escaping () -> Void
  ) {
    self.tabManager = tabManager  // Basically only held for TabTrayTransition
    let viewModel = TabGridViewModel(
      tabManager: tabManager,
      historyModel: historyModel,
      openTabsModel: openTabsModel,
      toolbarUrlActionsDelegate: toolbarUrlActionsDelegate,
      profileController: profileController,
      windowProtection: windowProtection
    )
    containerView = .init(isPrivateBrowsing: viewModel.isPrivateBrowsing)
    super.init(
      rootView: TabGridView(
        viewModel: viewModel,
        containerView: containerView,
        openGroupGrid: openGroupGrid,
        didAddTab: didAddTab
      )
    )
  }

  @available(*, unavailable)
  required init(coder: NSCoder) {
    fatalError()
  }
}

/// The grid of the open group, which the tray transition animates from when it holds the
/// selected tab
final class TabGroupGridReference {
  weak var containerView: TabGridContainerView?
}

struct TabGridView: View {
  @Bindable var viewModel: TabGridViewModel
  var containerView: TabGridContainerView
  var openGroupGrid: TabGroupGridReference
  var didAddTab: () -> Void

  @Environment(\.dismiss) private var dismiss
  @Environment(\.colorScheme) private var colorScheme
  @Environment(\.horizontalSizeClass) private var horizontalSizeClass

  @State private var editMode: EditMode = .inactive
  /// Items picked in selection mode. A selected group stands for every tab in it.
  @State private var selectedItems: Set<TabGridItem.ID> = []
  /// The selection cleared by starting a new group, given back if the group is not created
  @State private var selectionBeforeNewGroup: (editMode: EditMode, items: Set<TabGridItem.ID>)?
  /// The selection of the group a new group was started from, given back if it is reopened
  @State private var groupSelectionBeforeNewGroup: TabGroupSelection?
  @ObservedObject private var privateBrowsingOnly = Preferences.Privacy.privateBrowsingOnly

  private enum DestinationSheet: Int, Identifiable, Hashable {
    case syncedTabs
    case history
    case privateTabsSettings

    var id: Int {
      rawValue
    }
  }

  private enum ActiveShredMode: Equatable {
    case selectedTab
    /// The tabs picked when the shred was asked for, which need not be the selection
    case tabs(Set<TabState.ID>)
    case allTabs
  }

  @State private var insets: EdgeInsets = .zero
  @State private var destinationSheet: DestinationSheet?
  @State private var isSyncSettingsPresented: Bool = false
  @State private var isShredAlertPresented: Bool = false
  @State private var activeShredMode: ActiveShredMode?
  @State private var isShredAnimationVisible: Bool = false

  var browserColors: BrowserColors {
    viewModel.isPrivateBrowsing ? .privateMode : .standard
  }

  private var syncSettingsController: UIViewController {
    guard let profileController = viewModel.profileController else { return .init() }
    let controller: UIViewController
    if Preferences.Chromium.syncEnabled.value {
      controller = SyncSettingsTableViewController(
        isModallyPresented: true,
        braveCoreMain: profileController,
        windowProtection: viewModel.windowProtection
      )
    } else {
      controller = SyncWelcomeViewController(
        braveCore: profileController,
        windowProtection: viewModel.windowProtection,
        isModallyPresented: true
      )
    }
    return UINavigationController(rootViewController: controller)
  }

  private var isSearchBarHidden: Bool {
    (viewModel.isPrivateBrowsing && viewModel.items.isEmpty && !viewModel.isSearching)
      || editMode == .active
  }

  var body: some View {
    VStack {
      if viewModel.isPrivateBrowsing, viewModel.items.isEmpty, !viewModel.isSearching {
        if !viewModel.isPrivateTabsLocked {
          GeometryReader { proxy in
            ScrollView {
              PrivateModeInfoView()
                .padding(40)
                .frame(maxWidth: .infinity, minHeight: proxy.size.height)
            }
            .scrollBounceBehavior(.basedOnSize)
          }
          .safeAreaPadding(insets)
          .transition(.opacity)
        }
      } else {
        let isGridHidden = viewModel.isPrivateBrowsing && !viewModel.isSceneActive
        TabGridContainerViewRepresentable(
          viewModel: viewModel,
          containerView: containerView,
          items: viewModel.items,
          isPrivateBrowsing: viewModel.isPrivateBrowsing,
          insets: insets,
          contextMenuForItems: { items in
            contextMenu(for: items)
          },
          contextMenuForGroup: { group in
            contextMenu(for: group)
          },
          selectedItems: $selectedItems
        )
        .opacity(isGridHidden ? 0 : 1)
        .accessibilityHidden(isGridHidden)
        .osAvailabilityModifiers { content in
          if #available(iOS 26.0, *) {
            // For Liquid Glass progressive blur
            content
              .ignoresSafeArea(.container, edges: .vertical)
          } else {
            content
          }
        }
      }
    }
    .environment(\.editMode, $editMode)
    .onChange(of: viewModel.items.map(\.id)) { _, itemIDs in
      // A selected item can leave the grid, such as a group that was ungrouped
      selectedItems.formIntersection(itemIDs)
    }
    .frame(maxWidth: .infinity, maxHeight: .infinity)
    .osAvailabilityModifiers { content in
      if #available(iOS 26.0, *) {
        // On 26 we will instead use `UIScrollEdgeElementContainerInteraction` to show progressive
        // blurs under the header & footer
        content
      } else {
        content
          .mask {
            // TODO: Test Performance of this mask w/ and w/o drawingGroup
            let radius = 5.0
            Color.black
              .blur(radius: radius)
              .padding(.horizontal, -(radius * 2))
              .padding(insets)
              .animation(.toolbarsSizeAnimation, value: insets)
          }
      }
    }
    .background(alignment: .top) {
      if viewModel.isPrivateBrowsing, horizontalSizeClass == .compact {
        // Decorative blur
        Color(braveSystemName: .primitivePrivateWindow20)
          .aspectRatio(1.5, contentMode: .fit)
          .ignoresSafeArea()
          .blur(radius: 100)
      }
    }
    .background(Color(uiColor: browserColors.tabSwitcherBackground))
    .overlay(alignment: .top) {
      VStack(spacing: 12) {
        if editMode == .active {
          editModeHeaderBar
            .transition(.blurReplace)
        } else {
          headerBar
            .transition(.blurReplace.animation(.default))
        }
      }
      .padding(.horizontal, 16)
      // Asymmetrical padding because the bottom needs to account for some distance to the grid
      .padding(.top, 8)
      .padding(.bottom, 12)
      .onGeometryChange(for: CGFloat.self, of: \.size.height) {
        insets.top = $0
      }
      .contentShape(.rect)  // Dont trigger background tap from tapping empty area
    }
    .overlay(alignment: .bottom) {
      VStack {
        Group {
          if editMode == .active {
            editModeFooterBar
          } else if !viewModel.isSearching {
            footerBar
          }
        }
        .transition(.blurReplace)
      }
      .onGeometryChange(for: CGFloat.self, of: \.size.height) {
        insets.bottom = $0
      }
      .contentShape(.rect)  // Dont trigger background tap from tapping empty area
    }
    .onChange(of: viewModel.isSearching) { oldValue, newValue in
      // Reset the bottom inset since we hide the footer when searching
      if newValue {
        insets.bottom = 0
      }
    }
    .background {
      orphanKeyboardShortcuts
        .disabled(viewModel.isSearching || editMode == .active)
    }
    // An open group covers the tray, whose buttons, shortcuts and VoiceOver elements would
    // otherwise still be reachable
    .disabled(viewModel.openGroupItem != nil)
    .accessibilityHidden(viewModel.openGroupItem != nil)
    .onChange(of: viewModel.pendingGroupID) { pendingGroupID, newPendingGroupID in
      if let pendingGroupID, newPendingGroupID == nil {
        newGroupStoppedPending(pendingGroupID)
      }
    }
    .onChange(of: viewModel.openGroupID) { _, openGroupID in
      if openGroupID == nil {
        // The group's grid took the arrow keys when it appeared
        containerView.becomeFirstResponder()
      }
    }
    .sheet(item: $destinationSheet) { item in
      switch item {
      case .syncedTabs:
        if let openTabsModel = viewModel.openTabsModel {
          SyncedTabsView(
            openTabs: openTabsModel,
            urlActionHandler: viewModel.toolbarUrlActionsDelegate
          ) {
            isSyncSettingsPresented = true
          }
          .sheet(isPresented: $isSyncSettingsPresented) {
            UIKitController(syncSettingsController)
          }
        }
      case .history:
        if let historyModel = viewModel.historyModel {
          HistoryView(model: historyModel)
        }
      case .privateTabsSettings:
        TabGridPrivateTabsSettings(viewModel: viewModel)
          .presentationDetents([.medium])
          .colorScheme(.dark)
          .preferredColorScheme(.dark)
      }
    }
    .alert(
      Strings.Shields.shredSiteDataConfirmationTitle,
      isPresented: $isShredAlertPresented,
      presenting: activeShredMode,
      actions: { _ in
        Button(role: .destructive) {
          isShredAnimationVisible = true
        } label: {
          Text(Strings.Shields.shredDataButtonTitle)
        }
        .keyboardShortcut(.defaultAction)
      },
      message: { shredMode in
        let message =
          switch shredMode {
          case .allTabs:
            Strings.Shields.shredSiteAllTabsConfirmationMessage
          case .tabs:
            Strings.Shields.shredSiteSelectedTabsConfirmationMessage
          case .selectedTab:
            Strings.Shields.shredSiteDataConfirmationMessage
          }
        Text(message)
      }
    )
    .overlay {
      if case .group(let group, let tabs) = viewModel.openGroupItem {
        TabGroupDetailView(
          viewModel: viewModel,
          grid: openGroupGrid,
          group: group,
          tabs: tabs,
          didAddTab: didAddTab,
          selectionBeforeNewGroup: $groupSelectionBeforeNewGroup
        )
        // Another group gets a fresh view, not this one's title edit or selection
        .id(group.id)
        .transition(.opacity)
      }
    }
    .overlay {
      if isShredAnimationVisible, let shredMode = activeShredMode {
        LottieView(animation: .named("shred", bundle: .module))
          .configure { view in
            // resizable modifier below doesn't actually adjust the fill mode so we need to
            // configure this separately
            view.contentMode = .scaleAspectFill
          }
          .resizable()
          .playing(loopMode: .playOnce)
          .animationDidFinish { _ in
            let originalTabIDs = Set(viewModel.items.flatMap(\.tabs).map(\.id))
            var dismissAfterShred = originalTabIDs.count == 1 || shredMode == .allTabs
            switch shredMode {
            case .selectedTab:
              viewModel.shredSelectedTab()
            case .tabs(let tabIDs):
              let affectedTabsIDs = viewModel.shredSelectedTabs(tabIDs)
              if !dismissAfterShred {
                dismissAfterShred = originalTabIDs.count == affectedTabsIDs.count
              }
            case .allTabs:
              viewModel.shredAllTabs()
            }
            withAnimation {
              isShredAnimationVisible = false
              activeShredMode = nil
              editMode = .inactive
              selectedItems = []
            }
            if dismissAfterShred {
              dismiss()
            }
          }
          .frame(maxWidth: .infinity, maxHeight: .infinity)
          .ignoresSafeArea()
          .transition(.opacity)
      }
    }
    .colorScheme(viewModel.isPrivateBrowsing ? .dark : colorScheme)
    .preferredColorScheme(viewModel.isPrivateBrowsing ? .dark : colorScheme)
  }

  /// Keyboard shortcuts that handle actions not associated with a particular user-facing button
  var orphanKeyboardShortcuts: some View {
    ZStack {
      Button {
        viewModel.closeSelectedTab()
        dismiss()
      } label: {
        Text(Strings.Hotkey.closeTabFromTabTrayKeyCodeTitle)
      }
      .keyboardShortcut("w", modifiers: .command)

      Button {
        viewModel.closeAllTabs()
        dismiss()
      } label: {
        Text(Strings.Hotkey.closeAllTabsFromTabTrayKeyCodeTitle)
      }
      .keyboardShortcut("w", modifiers: [.command, .shift])

      Button {
        viewModel.isPrivateBrowsing.toggle()
      } label: {
        Text(
          viewModel.isPrivateBrowsing
            ? Strings.Hotkey.switchToNonPBMKeyCodeTitle : Strings.Hotkey.switchToPBMKeyCodeTitle
        )
      }
      .keyboardShortcut("`", modifiers: .command)

      Button {
        viewModel.addAndSelectRecentlyClosedTab()
        dismiss()
      } label: {
        Text(Strings.Hotkey.recentlyClosedTabTitle)
      }
      .disabled(!viewModel.hasRecentlyClosedTabs)
      .keyboardShortcut("t", modifiers: [.command, .shift])

      Button {
        withAnimation {
          viewModel.isSearching = true
        }
      } label: {
        Text(Strings.tabTraySearchBarTitle)
      }
      .keyboardShortcut("f", modifiers: [.command])
    }
    .hidden()
    .accessibilityHidden(true)
  }

  var headerBar: some View {
    HStack(spacing: 12) {
      if !viewModel.isSearching {
        moreMenu
          .transition(.blurReplace)
      }
      if !isSearchBarHidden {
        TabGridSearchBar(
          text: $viewModel.searchQuery,
          isFocused: $viewModel.isSearching,
          scrollView: containerView.collectionView
        )
        .frame(maxWidth: .infinity, minHeight: 44)
      } else if !viewModel.isSearching {
        Spacer()
      }
      if !viewModel.isSearching, !viewModel.items.isEmpty {
        shredMenu
          .transition(.blurReplace)
      }
    }
    .animation(.toolbarsSizeAnimation, value: viewModel.isSearching)
    .fixedSize(horizontal: false, vertical: true)
    .containerCornerOffset(.leading, sizeToFit: true)
    .foregroundStyle(Color(braveSystemName: .textSecondary))
    .dynamicTypeSize(.xSmall..<DynamicTypeSize.accessibility2)
  }

  var moreMenu: some View {
    Menu {
      ControlGroup {
        Button {
          destinationSheet = .history
        } label: {
          Label(Strings.TabGrid.viewHistoryMenuItemLabel, braveSystemImage: "leo.history")
        }
        .accessibilityLabel(Strings.TabGrid.viewHistoryAccessibilityLabel)
        Button {
          destinationSheet = .syncedTabs
        } label: {
          Label(
            Strings.TabGrid.viewSyncedTabsMenuItemLabel,
            braveSystemImage: "leo.smartphone.laptop"
          )
        }
        .accessibilityLabel(Strings.TabGrid.viewSyncedTabsAccessibilityLabel)
      }
      .controlGroupStyle(.menu)
      if viewModel.isPrivateBrowsing && !privateBrowsingOnly.value {
        Section {
          Button {
            destinationSheet = .privateTabsSettings
          } label: {
            Label(Strings.TabGrid.privateTabsSettingsTitle, braveSystemImage: "leo.settings")
          }
        }
      }
      if !viewModel.items.isEmpty {
        Section {
          Button {
            withAnimation {
              editMode = .active
            }
          } label: {
            Label(
              Strings.TabGrid.selectTabsButtonTitle,
              braveSystemImage: "leo.check.circle-outline"
            )
          }
          Button(role: .destructive) {
            viewModel.closeAllTabs()
            dismiss()
          } label: {
            Label(Strings.TabGrid.closeAllTabsButtonTitle, braveSystemImage: "leo.close")
          }
        }
      }
    } label: {
      Label(Strings.TabGrid.moreMenuButtonTitle, braveSystemImage: "leo.more.horizontal")
        .labelStyle(.buttonIconOnly)
    }
    .plainHeaderIconButtonStyle()
    .menuOrder(.fixed)
    .accessibilityLabel(Strings.TabGrid.moreMenuButtonTitle)
  }

  var shredMenu: some View {
    Menu {
      Button {
        isShredAlertPresented = true
        activeShredMode = .selectedTab
      } label: {
        Text(viewModel.shredSelectedTabMenuTitle)
      }
      .disabled(!viewModel.isSelectedTabShredAvailable)
      Button(role: .destructive) {
        isShredAlertPresented = true
        activeShredMode = .allTabs
      } label: {
        Text(Strings.TabGrid.shredAllTabsButtonTitle)
      }
      .disabled(!viewModel.isShredMenuVisible)
    } label: {
      Label(Strings.TabGrid.shredTabsAccessibilityLabel, braveSystemImage: "leo.shred.data")
        .labelStyle(.buttonIconOnly)
    }
    .plainHeaderIconButtonStyle()
    .disabled(!viewModel.isShredMenuVisible)
  }

  var footerBar: some View {
    HStack {
      Button {
        viewModel.addTab()
        // Let the tab show up in the collection view first
        DispatchQueue.main.async { [self] in
          dismiss()
          didAddTab()
        }
      } label: {
        Label(Strings.TabGrid.newTabAccessibilityLabel, braveSystemImage: "leo.plus.add")
          .labelStyle(.buttonIconOnly)
      }
      .addTabIconButtonStyle()
      .keyboardShortcut("t", modifiers: [.command])
      Spacer()

      if !privateBrowsingOnly.value {
        TabGridModeSwitcher(
          isPrivateBrowsing: $viewModel.isPrivateBrowsing,
          regularTabCount: viewModel.regularTabCount
        )
        .scaledToFit()
        .dynamicTypeSize(.xSmall..<DynamicTypeSize.xxxLarge)
      }
      Spacer()

      Button {
        if viewModel.items.isEmpty {
          viewModel.addTab()
        }
        dismiss()
      } label: {
        Label(Strings.done, braveSystemImage: "leo.check.normal")
          .labelStyle(.buttonIconOnly)
      }
      .filledToolbarIconButtonStyle()
      .keyboardShortcut(.defaultAction)
    }
    .foregroundStyle(Color(braveSystemName: .textSecondary))
    .fontWeight(.medium)
    .padding(.horizontal, 16)
    .padding(.vertical, 8)
    .dynamicTypeSize(.xSmall..<DynamicTypeSize.accessibility2)
  }

  var editModeHeaderBar: some View {
    HStack {
      HStack {
        Text(Strings.TabGrid.selectedTabs)
          .foregroundStyle(Color(braveSystemName: .textPrimary))
        Text(viewModel.tabIDs(in: selectedItems).count, format: .number)
          .foregroundStyle(Color(braveSystemName: .textTertiary))
      }
      .accessibilityElement()
      .font(.title3.weight(.semibold))
      Spacer()
      Button {
        withAnimation {
          clearSelection()
        }
      } label: {
        Label(Strings.CancelString, braveSystemImage: "leo.close")
          .labelStyle(.titleOnly)
      }
      .plainHeaderIconButtonStyle()
    }
    .containerCornerOffset(.leading, sizeToFit: true)
    .padding(.vertical, 4)
  }

  var editModeFooterBar: some View {
    // Buttons drop their titles only when all of them don't fit, such as with Add to Group on a
    // phone
    ViewThatFits(in: .horizontal) {
      editModeFooterButtons(showsTitles: true)
      editModeFooterButtons(showsTitles: false)
    }
    .fontWeight(.medium)
    .padding(.horizontal, 16)
    .padding(.vertical, 8)
    .dynamicTypeSize(.xSmall..<DynamicTypeSize.accessibility2)
  }

  private func editModeFooterButtons(showsTitles: Bool) -> some View {
    let selectedTabIDs = viewModel.tabIDs(in: selectedItems)
    return HStack {
      Button {
        isShredAlertPresented = true
        activeShredMode = .tabs(selectedTabIDs)
      } label: {
        footerLabel(
          Strings.TabGrid.shredSelectedTabsButtonTitle,
          braveSystemImage: "leo.shred.data",
          showsTitle: showsTitles
        )
      }
      .plainToolbarIconButtonStyle()
      .disabled(
        selectedTabIDs.isEmpty || !viewModel.isShredAvailableForSelectedTabs(selectedTabIDs)
      )
      .frame(maxWidth: .infinity, alignment: .leading)

      if viewModel.canGroupTabs {
        addToGroupFooterMenu(adding: selectedTabIDs, showsTitle: showsTitles)
          .frame(maxWidth: .infinity, alignment: .center)
      }

      Button {
        withAnimation {
          let dismissAfterClose = selectedTabIDs.count == viewModel.tabCount
          viewModel.closeTabs(selectedTabIDs)
          clearSelection()
          if dismissAfterClose {
            dismiss()
          }
        }
      } label: {
        footerLabel(Strings.close, braveSystemImage: "leo.close", showsTitle: showsTitles)
      }
      .filledToolbarIconButtonStyle()
      .disabled(selectedTabIDs.isEmpty)
      .frame(maxWidth: .infinity, alignment: .trailing)
    }
  }

  @ViewBuilder
  private func footerLabel(
    _ title: String,
    braveSystemImage: String,
    showsTitle: Bool
  ) -> some View {
    if showsTitle {
      Label(title, braveSystemImage: braveSystemImage)
    } else {
      Label(title, braveSystemImage: braveSystemImage)
        .labelStyle(.buttonIconOnly)
    }
  }

  /// A menu in the footer for adding the selected tabs to an existing group or a new one. With no
  /// groups yet, this is the action itself rather than a menu of one item.
  @ViewBuilder
  private func addToGroupFooterMenu(
    adding tabIDs: Set<TabState.ID>,
    showsTitle: Bool
  ) -> some View {
    if viewModel.tabGroups.isEmpty {
      Button {
        createGroup(adding: tabIDs)
      } label: {
        footerLabel(
          Strings.TabGrid.addTabToNewGroupMenuTitle,
          braveSystemImage: "leo.group.new-tab",
          showsTitle: showsTitle
        )
      }
      .plainToolbarIconButtonStyle()
      .disabled(tabIDs.isEmpty)
    } else {
      Menu {
        Section(Strings.TabGrid.addToGroupButtonTitle) {
          ForEach(viewModel.tabGroups) { group in
            Button(group.title) {
              addTabs(tabIDs, to: group)
            }
          }
        }
        Section {
          Button {
            createGroup(adding: tabIDs)
          } label: {
            Label(Strings.TabGrid.newGroupMenuTitle, braveSystemImage: "leo.group.new-tab")
          }
        }
      } label: {
        footerLabel(
          Strings.TabGrid.addToGroupButtonTitle,
          braveSystemImage: "leo.group.new-tab",
          showsTitle: showsTitle
        )
      }
      .menuOrder(.fixed)
      .plainToolbarIconButtonStyle()
      .disabled(tabIDs.isEmpty)
    }
  }

  private func addTabs(_ tabIDs: Set<TabState.ID>, to group: TabGroup) {
    clearSelection()
    viewModel.addTabs(tabIDs, to: group)
  }

  /// Opens a new group of the tabs for the user to name. It is only created once named.
  private func createGroup(adding tabIDs: Set<TabState.ID>) {
    let selection = (editMode: editMode, items: selectedItems)
    guard viewModel.startNewGroup(adding: tabIDs) else { return }
    selectionBeforeNewGroup = selection
    clearSelection()
  }

  /// Gives back the selection that starting a new group cleared, unless the group was created
  private func newGroupStoppedPending(_ groupID: TabGroup.ID) {
    // The source group's view takes its selection back once it reopens
    if let groupSelection = groupSelectionBeforeNewGroup,
      viewModel.openGroupID != groupSelection.groupID
    {
      groupSelectionBeforeNewGroup = nil
    }
    guard let selection = selectionBeforeNewGroup else { return }
    selectionBeforeNewGroup = nil
    // A created group stays open
    guard viewModel.openGroupID != groupID else { return }
    withAnimation {
      editMode = selection.editMode
      selectedItems = selection.items.intersection(viewModel.items.map(\.id))
    }
  }

  private func contextMenu(for items: [TabGridItem]) -> UIMenu? {
    let itemIDs = Set(items.map(\.id))
    let tabIDs = Set(items.flatMap(\.tabs).map(\.id))
    let isShredAvailable = viewModel.isShredAvailableForSelectedTabs(tabIDs)
    let allItemsAreSelected = editMode == .active && selectedItems == itemIDs
    var selectAndShredChildren: [UIMenuElement] = []
    if viewModel.canGroupTabs {
      selectAndShredChildren.append(addToGroupMenu(for: tabIDs))
    }
    selectAndShredChildren.append(contentsOf: [
      UIAction(
        title: allItemsAreSelected
          ? Strings.TabGrid.deselectTabsButtonTitle : Strings.TabGrid.selectTabsButtonTitle,
        image: UIImage(braveSystemNamed: "leo.check.circle-outline"),
        handler: { _ in
          withAnimation {
            if allItemsAreSelected {
              selectedItems = []
            } else {
              selectedItems.formUnion(itemIDs)
            }
            editMode = .active
          }
        }
      ),
      UIAction(
        title: Strings.Shields.shredSiteData,
        image: UIImage(braveSystemNamed: "leo.shred.data"),
        attributes: .destructive.union(!isShredAvailable ? .disabled : []),
        handler: { _ in
          activeShredMode = .tabs(tabIDs)
          isShredAlertPresented = true
        }
      ),
    ])
    let selectAndShred = UIMenu(options: .displayInline, children: selectAndShredChildren)
    let closeTabs = UIMenu(
      options: .displayInline,
      children: [
        UIAction(
          title: Strings.closeAllOtherTabsTitle,
          image: UIImage(braveSystemNamed: "leo.close"),
          attributes: .destructive.union(viewModel.tabCount == tabIDs.count ? .disabled : []),
          handler: { _ in
            withAnimation {
              viewModel.closeOtherTabs(tabIDs)
              editMode = .inactive
              selectedItems = []
            }
          }
        ),
        UIAction(
          title: tabIDs.count == 1 ? Strings.TabGrid.closeTab : Strings.TabGrid.closeTabs,
          image: UIImage(braveSystemNamed: "leo.close"),
          attributes: .destructive,
          handler: { _ in
            withAnimation {
              let dismissAfterClose = tabIDs.count == viewModel.tabCount
              editMode = .inactive
              viewModel.closeTabs(tabIDs)
              selectedItems = []
              if dismissAfterClose {
                dismiss()
              }
            }
          }
        ),
      ]
    )
    return UIMenu(children: [
      selectAndShred,
      closeTabs,
    ])
  }

  /// Adds the tabs to a chosen group, or to a new group once it is named. With no groups yet
  /// this is a single action, since a submenu would only contain that action.
  private func addToGroupMenu(for tabIDs: Set<TabState.ID>) -> UIMenuElement {
    let createGroup = UIAction(
      title: Strings.TabGrid.newGroupMenuTitle,
      image: UIImage(braveSystemNamed: "leo.group.new-tab")
    ) { _ in
      createGroup(adding: tabIDs)
    }
    if viewModel.tabGroups.isEmpty {
      createGroup.title = Strings.TabGrid.addTabToNewGroupMenuTitle
      return createGroup
    }
    let existingGroups = viewModel.tabGroups.map { group in
      UIAction(title: group.title) { _ in
        addTabs(tabIDs, to: group)
      }
    }
    return UIMenu(
      title: Strings.TabGrid.addTabToGroupMenuTitle,
      image: UIImage(braveSystemNamed: "leo.plus.add"),
      children: existingGroups + [
        UIMenu(options: .displayInline, children: [createGroup])
      ]
    )
  }

  private func contextMenu(for group: TabGroup) -> UIMenu? {
    let groupTabIDs = viewModel.tabIDs(in: [.group(group.id)])
    let groupIsSelected = selectedItems.contains(.group(group.id))
    let isShredAvailable = viewModel.isShredAvailableForSelectedTabs(groupTabIDs)
    let selectAndShred = UIMenu(
      options: .displayInline,
      children: [
        UIAction(
          title: groupIsSelected
            ? Strings.TabGrid.deselectTabsButtonTitle : Strings.TabGrid.selectTabsButtonTitle,
          image: UIImage(braveSystemNamed: "leo.check.circle-outline")
        ) { _ in
          withAnimation {
            if groupIsSelected {
              selectedItems.remove(.group(group.id))
            } else {
              selectedItems.insert(.group(group.id))
            }
            editMode = .active
          }
        },
        UIAction(
          title: Strings.Shields.shredSiteData,
          image: UIImage(braveSystemNamed: "leo.shred.data"),
          attributes: .destructive.union(!isShredAvailable ? .disabled : [])
        ) { _ in
          activeShredMode = .tabs(groupTabIDs)
          isShredAlertPresented = true
        },
      ]
    )
    let closeTabs = UIMenu(
      options: .displayInline,
      children: [
        UIAction(
          title: Strings.TabGrid.ungroupMenuTitle,
          image: UIImage(braveSystemNamed: "leo.group.ungroup")
        ) { _ in
          viewModel.ungroup(group)
        },
        UIAction(
          title: Strings.closeAllOtherTabsTitle,
          image: UIImage(braveSystemNamed: "leo.close"),
          attributes: .destructive.union(groupTabIDs.count == viewModel.tabCount ? .disabled : [])
        ) { _ in
          withAnimation {
            viewModel.closeOtherTabs(groupTabIDs)
            editMode = .inactive
            selectedItems = []
          }
        },
        UIAction(
          title: Strings.TabGrid.closeGroupTabsMenuTitle,
          image: UIImage(braveSystemNamed: "leo.close"),
          attributes: .destructive
        ) { _ in
          let dismissAfterClose = viewModel.closesAllTabs(in: group)
          viewModel.closeTabs(in: group)
          if dismissAfterClose {
            dismiss()
          }
        },
      ]
    )
    return UIMenu(children: [selectAndShred, closeTabs])
  }

  private func clearSelection() {
    withAnimation {
      editMode = .inactive
      selectedItems = []
    }
  }
}

extension View {
  func plainHeaderIconButtonStyle() -> some View {
    self
      .controlSize(.regular)
      .osAvailabilityModifiers { content in
        if #available(iOS 26.0, *) {
          content.buttonStyle(.plainGlass)
        } else {
          content.buttonStyle(.plainFaint)
        }
      }
      .fixedSize()
  }

  func addTabIconButtonStyle() -> some View {
    self
      .controlSize(.regular)
      .osAvailabilityModifiers { content in
        if #available(iOS 26.0, *) {
          content.buttonStyle(.plainGlass)
        } else {
          content.buttonStyle(TabGridLegacyAddTabButtonStyle())
        }
      }
      .fixedSize()
  }

  func plainToolbarIconButtonStyle() -> some View {
    self
      .controlSize(.regular)
      .osAvailabilityModifiers { content in
        if #available(iOS 26.0, *) {
          content.buttonStyle(.plainGlass)
        } else {
          content.buttonStyle(.plainBordered)
        }
      }
      .fixedSize()
  }

  func filledToolbarIconButtonStyle() -> some View {
    self
      .controlSize(.regular)
      .osAvailabilityModifiers { content in
        if #available(iOS 26.0, *) {
          content.buttonStyle(.glassFilled)
        } else {
          content.buttonStyle(.filled)
        }
      }
      .fixedSize()
  }
}

/// Pre-iOS 26 add-tab button style: a light filled circle with a dark icon per the tab tray design spec.
private struct TabGridLegacyAddTabButtonStyle: ButtonStyle {
  @Environment(\.isEnabled) private var isEnabled

  func makeBody(configuration: Configuration) -> some View {
    configuration.label
      .padding(12)
      .foregroundStyle(Color(braveSystemName: isEnabled ? .iconDefault : .textDisabled))
      .background {
        if isEnabled {
          Color(braveSystemName: .containerBackground)
            .mix(
              with: Color(braveSystemName: .fixedForeground),
              by: configuration.isPressed ? 0.1 : 0
            )
        } else {
          Color(braveSystemName: .iconDefault).opacity(0.07)
        }
      }
      .clipShape(.circle)
      .contentShape(.circle)
      .hoverEffect()
      .animation(.linear(duration: 0.15), value: isEnabled)
  }
}

// We must use a UISegmentedControl directly as you cannot change the height of a PickerView using
// a segmented picker style
private struct TabGridModeSwitcher: UIViewRepresentable {
  @Binding var isPrivateBrowsing: Bool
  var regularTabCount: Int

  private var tabCount: String {
    String.localizedStringWithFormat(Strings.TabGrid.tabsCountFormat, regularTabCount)
  }

  private var controlHeight: CGFloat {
    if #available(iOS 26.0, *) {
      44
    } else {
      40
    }
  }

  // A segmented control that puts a glass visual effect in the background and assigns it a tint
  // based on the `backgroundColor` provided
  @available(iOS 26.0, *)
  private class GlassBackedSegmentedControl: UISegmentedControl {
    private let backgroundView = UIVisualEffectView(effect: UIGlassEffect(style: .clear))

    override init(items: [Any]?) {
      super.init(items: items)

      insertSubview(backgroundView, at: 0)
      backgroundView.layer.cornerCurve = .continuous
    }

    @available(*, unavailable)
    required init(coder: NSCoder) {
      fatalError()
    }

    override func layoutSubviews() {
      super.layoutSubviews()

      backgroundView.frame = bounds
      backgroundView.layer.cornerRadius = layer.cornerRadius
    }

    override var backgroundColor: UIColor? {
      get {
        super.backgroundColor
      }
      set {
        // Only way to set a new tint is to replace the whole effect
        let newEffect = UIGlassEffect(style: .clear)
        newEffect.tintColor = newValue
        backgroundView.effect = newEffect
        super.backgroundColor = .clear
      }
    }
  }

  func makeUIView(context: Context) -> UISegmentedControl {
    let items: [Any] = [
      tabCount,
      Strings.TabGrid.privateBrowsingModeTitle,
    ]
    let uiView: UISegmentedControl
    if #available(iOS 26.0, *) {
      uiView = GlassBackedSegmentedControl(items: items)
    } else {
      uiView = UISegmentedControl(items: items)
    }
    uiView.addAction(
      .init(handler: { [unowned uiView] _ in
        isPrivateBrowsing = uiView.selectedSegmentIndex == 1
      }),
      for: .valueChanged
    )
    uiView.selectedSegmentTintColor = UIColor(braveSystemName: .containerBackground)
    return uiView
  }

  func updateUIView(_ uiView: UISegmentedControl, context: Context) {
    uiView.setTitle(tabCount, forSegmentAt: 0)
    uiView.selectedSegmentIndex = isPrivateBrowsing ? 1 : 0
    uiView.backgroundColor = UIColor(
      braveSystemName: isPrivateBrowsing ? .privateWindow10 : .neutral10
    )
    let titleFont = UIFont.preferredFont(
      for: .subheadline,
      weight: .medium,
      traitCollection: .init(
        preferredContentSizeCategory: uiView.traitCollection.toolbarButtonContentSizeCategory
      )
    )
    uiView.setTitleTextAttributes(
      [
        .font: titleFont,
        .foregroundColor: isPrivateBrowsing
          ? UIColor.white : UIColor(braveSystemName: .iconDefault),
      ],
      for: .selected
    )
    uiView.setTitleTextAttributes(
      [
        .font: titleFont,
        .foregroundColor: UIColor(braveSystemName: .iconDefault),
      ],
      for: .normal
    )
  }

  func sizeThatFits(
    _ proposal: ProposedViewSize,
    uiView: UISegmentedControl,
    context: Context
  ) -> CGSize? {
    let idealWidth = uiView.intrinsicContentSize.width + 44
    return .init(
      width: proposal.width.map { min($0, idealWidth) } ?? idealWidth,
      height: controlHeight
    )
  }
}

private struct PrivateModeInfoView: View {
  var body: some View {
    VStack(spacing: 48) {
      Label {
        Text(Strings.TabGrid.privateBrowsingInfoTitle)
          .foregroundStyle(.white)
      } icon: {
        Image(braveSystemName: "leo.product.private-window")
          .foregroundStyle(Color(braveSystemName: .iconInteractive))
      }
      .font(.title2.weight(.semibold))
      VStack(spacing: 24) {
        BulletPointView(
          icon: "leo.product.private-window",
          title: Strings.TabGrid.privateBrowsingInfoBulletOneTitle,
          description: Strings.TabGrid.privateBrowsingInfoBulletOneBody
        )
        BulletPointView(
          icon: "leo.antenna",
          title: Strings.TabGrid.privateBrowsingInfoBulletTwoTitle,
          description: Strings.TabGrid.privateBrowsingInfoBulletTwoBody
        )
        BulletPointView(
          icon: "leo.product.vpn",
          title: Strings.TabGrid.privateBrowsingInfoBulletThreeTitle,
          description: Strings.TabGrid.privateBrowsingInfoBulletThreeBody
        )
      }
    }
  }

  private struct BulletPointView: View {
    var icon: String
    var title: String
    var description: String

    @ScaledMetric private var iconSize = 32

    var body: some View {
      HStack(alignment: .top, spacing: 16) {
        Image(braveSystemName: icon)
          .foregroundStyle(Color(braveSystemName: .primitivePrivateWindow60))
          .frame(width: iconSize, height: iconSize)
          .background(Color(braveSystemName: .primitivePrivateWindow20), in: .circle)
        VStack(alignment: .leading, spacing: 2) {
          Text(title)
            .foregroundStyle(Color(braveSystemName: .primitivePrivateWindow90))
            .font(.callout.weight(.semibold))
          Text(description)
            .foregroundStyle(Color(braveSystemName: .primitivePrivateWindow80))
            .font(.footnote)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
      }
    }
  }
}

extension Animation {
  /// A shared animation that will be used when animating the toolbar size like when searching or
  /// entering multi-select mode
  static var toolbarsSizeAnimation: Animation {
    .spring(response: 0.3)
  }
}

#if DEBUG
#Preview {
  let viewModel = TabGridViewModel(
    tabManager: .init(
      windowId: .init(),
      rewards: nil,
      braveCore: nil,
      profile: FakeProfile(),
      privateBrowsingManager: .init(),
      tabCreationFactory: { _ in
        FakeTabState()
      }
    ),
    historyModel: nil,
    openTabsModel: MockOpenTabsModel(),
    toolbarUrlActionsDelegate: nil,
    profileController: nil,
    windowProtection: nil
  )
  TabGridView(
    viewModel: viewModel,
    containerView: .init(isPrivateBrowsing: viewModel.isPrivateBrowsing),
    openGroupGrid: .init(),
    didAddTab: {}
  )
}
#endif
