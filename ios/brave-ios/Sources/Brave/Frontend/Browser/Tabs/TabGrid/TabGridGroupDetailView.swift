// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveStrings
import DesignSystem
import Lottie
import Strings
import SwiftUI
import Web

/// A group's selection, kept while a new group started from it is named
struct TabGroupSelection {
  var groupID: TabGroup.ID
  var editMode: EditMode
  var tabs: Set<TabState.ID>
}

/// Shows the tabs of a single group on top of the tab grid
struct TabGroupDetailView: View {
  var viewModel: TabGridViewModel
  var group: TabGroup
  var didAddTab: () -> Void

  @Environment(\.dismiss) private var dismiss
  @State private var insets: EdgeInsets = .zero
  @State private var title = ""
  @State private var isEditingTitle = false
  @State private var discardTitleEdit = false
  @FocusState private var isTitleFocused: Bool
  @State private var gridAnimationsEnabled = false
  @State private var phase: Phase = .tile
  @State private var isInitialScrollReleased = false
  @State private var bloomedFrame: CGRect?
  @State private var editMode: EditMode = .inactive
  @State private var selectedTabs: Set<TabState.ID> = []
  @State private var isShredAlertPresented = false
  @State private var isShredAnimationVisible = false
  @State private var activeShredMode: ActiveShredMode?
  /// The selection given back if tabs moved to a new group return because it is not created
  @State private var selectionBeforeNewGroup: TabGroupSelection?

  private enum ActiveShredMode: Equatable {
    case selectedTab
    case selectedTabs
    case allTabs
  }

  /// Where the view is in blooming out of its group's tile and shrinking back into it
  private enum Phase {
    case tile
    case blooming
    case bloomed
    case shrinking
  }

  private var browserColors: BrowserColors {
    viewModel.isPrivateBrowsing ? .privateMode : .standard
  }

  var body: some View {
    TabGridContainerViewRepresentable(
      viewModel: viewModel,
      containerView: nil,
      items: viewModel.openGroupItems,
      isPrivateBrowsing: viewModel.isPrivateBrowsing,
      insets: insets,
      contextMenuForTabs: { tabs in
        contextMenu(for: tabs)
      },
      contextMenuForGroup: { _ in nil },
      scrollsOnModeSwitch: false,
      isReorderingEnabled: false,
      isGroupDetail: true,
      animatesDifferences: gridAnimationsEnabled,
      defersInitialScroll: (currentPhase == .tile || currentPhase == .blooming)
        && !isInitialScrollReleased,
      selectedTabList: $selectedTabs,
      selectedGroupList: .constant([])
    )
    .frame(maxWidth: .infinity, maxHeight: .infinity)
    // The tray's edit mode does not apply here. This grid has its own selection.
    .environment(\.editMode, $editMode)
    .osAvailabilityModifiers { content in
      if #available(iOS 26.0, *) {
        content
      } else {
        // The same edge fade the tray uses under its bars. iOS 26 draws that with a scroll edge
        // effect instead.
        content
          .mask {
            let radius = 5.0
            Color.black
              .blur(radius: radius)
              .padding(.horizontal, -(radius * 2))
              .padding(insets)
              .animation(.toolbarsSizeAnimation, value: insets)
          }
      }
    }
    .background {
      Color(uiColor: browserColors.tabSwitcherBackground)
        .ignoresSafeArea()
        .clipShape(.rect(cornerRadius: isShowingBloomed ? 0 : 16, style: .continuous))
    }
    .osAvailabilityModifiers { content in
      if #available(iOS 26.0, *) {
        // The grid runs under the bars for the scroll edge effect
        content
          .ignoresSafeArea(.all, edges: .vertical)
      } else {
        // The edge fade is measured from the safe area, where the header and footer sit. Renaming
        // the group still must not resize the grid around the keyboard.
        content
          .ignoresSafeArea(.keyboard)
      }
    }
    .overlay(alignment: .top) {
      header
        .padding(.horizontal, 16)
        .padding(.top, 8)
        .padding(.bottom, 12)
        .onGeometryChange(for: CGFloat.self, of: \.size.height) {
          insets.top = $0
        }
        .contentShape(.rect)
    }
    .overlay(alignment: .bottom) {
      if editMode == .active {
        selectionFooter
          .transition(.blurReplace)
          .onGeometryChange(for: CGFloat.self, of: \.size.height) {
            insets.bottom = $0
          }
      }
    }
    .onChange(of: editMode) {
      if editMode != .active {
        selectedTabs = []
        insets.bottom = 0
      }
    }
    .scaleEffect(isShowingBloomed ? CGSize(width: 1, height: 1) : tileScale)
    .offset(isShowingBloomed ? .zero : tileOffset)
    .opacity(isShowingBloomed ? 1 : 0)
    .allowsHitTesting(isShowingBloomed)
    .background {
      Color.clear
        .onGeometryChange(for: CGRect.self) {
          $0.frame(in: .global)
        } action: { frame in
          guard bloomedFrame == nil, !frame.isEmpty else { return }
          bloomedFrame = frame
          bloom()
        }
    }
    .onAppear {
      if viewModel.isOpenGroupRestored {
        // Moving its tabs to a new group stops the group counting as restored
        phase = .bloomed
        DispatchQueue.main.async {
          gridAnimationsEnabled = true
        }
      }
      title = viewModel.openGroupTitle
      if viewModel.consumeNamingRequest() {
        startNaming()
      }
    }
    .onChange(of: viewModel.openGroup?.id) {
      // The tray is already open when tabs are moved into a new group, so appear does not run again
      if viewModel.consumeNamingRequest() {
        startNaming()
      } else if let selection = selectionBeforeNewGroup, selection.groupID == group.id {
        selectionBeforeNewGroup = nil
        editMode = selection.editMode
        selectedTabs = selection.tabs.intersection(
          viewModel.openGroupItems.flatMap(\.tabs).map(\.id)
        )
      }
    }
    .onChange(of: viewModel.openGroupTitle) {
      if viewModel.consumeNamingRequest() {
        startNaming()
      } else if !isTitleFocused && !isEditingTitle {
        title = viewModel.openGroupTitle
      }
    }
    .onChange(of: isTitleFocused) {
      if !isTitleFocused {
        if discardTitleEdit {
          discardTitleEdit = false
          title = viewModel.openGroupTitle
          viewModel.discardPendingGroup()
        } else {
          commitTitle()
        }
        isEditingTitle = false
      }
    }
    .alert(
      Strings.Shields.shredSiteDataConfirmationTitle,
      isPresented: $isShredAlertPresented,
      presenting: activeShredMode
    ) { _ in
      Button(role: .destructive) {
        isShredAnimationVisible = true
      } label: {
        Text(Strings.Shields.shredDataButtonTitle)
      }
      .keyboardShortcut(.defaultAction)
    } message: { shredMode in
      let message =
        switch shredMode {
        case .allTabs:
          Strings.Shields.shredSiteAllTabsConfirmationMessage
        case .selectedTabs:
          Strings.Shields.shredSiteSelectedTabsConfirmationMessage
        case .selectedTab:
          Strings.Shields.shredSiteDataConfirmationMessage
        }
      Text(message)
    }
    .overlay {
      shredAnimationOverlay
    }
  }

  /// Plays once a shred is confirmed, and shreds the tabs when it finishes
  @ViewBuilder
  private var shredAnimationOverlay: some View {
    if isShredAnimationVisible, let shredMode = activeShredMode {
      LottieView(animation: .named("shred", bundle: .module))
        .configure { view in
          view.contentMode = .scaleAspectFill
        }
        .resizable()
        .playing(loopMode: .playOnce)
        .animationDidFinish { _ in
          let originalTabIDs = Set(viewModel.tabs.map(\.id))
          var dismissAfterShred = originalTabIDs.count == 1 || shredMode == .allTabs
          switch shredMode {
          case .selectedTab:
            viewModel.shredSelectedTab()
          case .selectedTabs:
            let affectedTabIDs = viewModel.shredSelectedTabs(selectedTabs)
            if !dismissAfterShred {
              dismissAfterShred = originalTabIDs.count == affectedTabIDs.count
            }
          case .allTabs:
            viewModel.shredAllTabs()
          }
          withAnimation {
            isShredAnimationVisible = false
            activeShredMode = nil
            editMode = .inactive
            selectedTabs = []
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

  /// A group reopened with the tray is in place from its first frame, before `onAppear` records it
  /// as bloomed
  private var currentPhase: Phase {
    phase == .tile && viewModel.isOpenGroupRestored ? .bloomed : phase
  }

  private var isShowingBloomed: Bool {
    currentPhase == .blooming || currentPhase == .bloomed
  }

  private var tileScale: CGSize {
    guard let source = viewModel.openGroupSourceFrame, let bloomedFrame else {
      return CGSize(width: 0.9, height: 0.9)
    }
    return CGSize(
      width: source.width / bloomedFrame.width,
      height: source.height / bloomedFrame.height
    )
  }

  private var tileOffset: CGSize {
    guard let source = viewModel.openGroupSourceFrame, let bloomedFrame else { return .zero }
    return CGSize(
      width: source.midX - bloomedFrame.midX,
      height: source.midY - bloomedFrame.midY
    )
  }

  private func bloom() {
    guard currentPhase == .tile else { return }
    DispatchQueue.main.async {
      // A spring is logically complete before it settles on screen
      withAnimation(.bloomAnimation, completionCriteria: .removed) {
        phase = .blooming
      } completion: {
        guard phase == .blooming else { return }
        phase = .bloomed
        gridAnimationsEnabled = true
      }
      // The scroll to the current tab overlaps the end of the bloom
      DispatchQueue.main.asyncAfter(deadline: .now() + Animation.bloomDuration * 0.8) {
        isInitialScrollReleased = true
      }
    }
  }

  /// Shrinks the view back into its group's tile, then closes it
  private func collapse() {
    guard phase != .shrinking else { return }
    commitTitle()
    // A discarded new group may have reopened the group its tabs came from
    guard viewModel.openGroup?.id == group.id else { return }
    gridAnimationsEnabled = false
    withAnimation(.bloomAnimation) {
      phase = .shrinking
    } completion: {
      viewModel.closeOpenGroup()
    }
  }

  /// Clears the title and shows the name field. The field's placeholder asks for a name.
  private func startNaming() {
    title = ""
    isEditingTitle = true
  }

  /// Renames the group, or creates a new one with the name. A new group left without a name is
  /// closed without being created.
  private func commitTitle() {
    let newTitle = title.trimmingCharacters(in: .whitespacesAndNewlines)
    if viewModel.isPendingGroup(group) {
      if newTitle.isEmpty {
        viewModel.discardPendingGroup()
      } else {
        viewModel.createPendingGroup(named: newTitle)
        title = newTitle
      }
    } else if newTitle.isEmpty {
      title = viewModel.openGroupTitle
    } else {
      viewModel.renameGroup(group, to: newTitle)
      title = newTitle
    }
  }

  private func contextMenu(for tabs: [any TabState]) -> UIMenu? {
    let tabIDs = Set(tabs.map(\.id))
    let groupTabIDs = Set(viewModel.openGroupItems.flatMap(\.tabs).map(\.id))
    let isShredAvailable = viewModel.isShredAvailableForSelectedTabs(tabIDs)
    let allTabsAreSelected = editMode == .active && selectedTabs == tabIDs
    let selectAndShred = UIMenu(
      options: .displayInline,
      children: [
        UIAction(
          title: allTabsAreSelected
            ? Strings.TabGrid.deselectTabsButtonTitle : Strings.TabGrid.selectTabsButtonTitle,
          image: UIImage(braveSystemNamed: "leo.check.circle-outline")
        ) { _ in
          withAnimation {
            if allTabsAreSelected {
              selectedTabs = []
            } else {
              selectedTabs.formUnion(tabIDs)
            }
            editMode = .active
          }
        },
        UIAction(
          title: Strings.Shields.shredSiteData,
          image: UIImage(braveSystemNamed: "leo.shred.data"),
          attributes: .destructive.union(!isShredAvailable ? .disabled : [])
        ) { _ in
          selectedTabs.formUnion(tabIDs)
          activeShredMode = .selectedTabs
          isShredAlertPresented = true
        },
      ]
    )
    let closeTabs = UIMenu(
      options: .displayInline,
      children: [
        UIAction(
          title: Strings.closeAllOtherTabsTitle,
          image: UIImage(braveSystemNamed: "leo.close"),
          attributes: .destructive.union(groupTabIDs.count == tabIDs.count ? .disabled : [])
        ) { _ in
          withAnimation {
            viewModel.closeTabs(groupTabIDs.subtracting(tabIDs))
            editMode = .inactive
            selectedTabs = []
          }
        },
        UIAction(
          title: tabIDs.count == 1 ? Strings.TabGrid.closeTab : Strings.TabGrid.closeTabs,
          image: UIImage(braveSystemNamed: "leo.close"),
          attributes: .destructive
        ) { _ in
          withAnimation {
            let dismissAfterClose = tabIDs.count == viewModel.tabs.count
            editMode = .inactive
            viewModel.closeTabs(tabIDs)
            selectedTabs = []
            if dismissAfterClose {
              dismiss()
            }
          }
        },
      ]
    )
    let groupActions = UIMenu(
      options: .displayInline,
      children: [
        moveToGroupMenu(title: Strings.TabGrid.moveToGroupMenuTitle, for: tabIDs),
        UIAction(
          title: Strings.TabGrid.removeFromGroupMenuTitle,
          image: UIImage(braveSystemNamed: "leo.group.ungroup")
        ) { _ in
          withAnimation {
            editMode = .inactive
            selectedTabs = []
          }
          viewModel.removeFromGroup(tabIDs, group: group)
        },
      ]
    )
    return UIMenu(children: [groupActions, selectAndShred, closeTabs])
  }

  private func moveToGroupMenu(title: String, for tabIDs: Set<TabState.ID>) -> UIMenu {
    let items = moveDestinations(for: tabIDs)
    var children: [UIMenuElement] = []
    if !items.groups.isEmpty {
      children.append(
        UIMenu(
          title: title,
          options: .displayInline,
          children: items.groups.map { item in
            UIAction(title: item.title) { _ in item.perform() }
          }
        )
      )
    }
    children.append(
      UIMenu(
        options: .displayInline,
        children: [
          UIAction(
            title: items.newGroup.title,
            image: items.newGroup.systemImage.flatMap { UIImage(braveSystemNamed: $0) }
          ) { _ in
            items.newGroup.perform()
          }
        ]
      )
    )
    return UIMenu(
      title: title,
      image: UIImage(braveSystemNamed: "leo.folder.exchange"),
      children: children
    )
  }

  private var optionsMenu: some View {
    Menu {
      Section {
        Button {
          title = viewModel.openGroupTitle
          isEditingTitle = true
        } label: {
          Label(Strings.TabGrid.editGroupNameMenuTitle, braveSystemImage: "leo.edit.pencil")
        }
        Button {
          viewModel.ungroup(group)
        } label: {
          Label(Strings.TabGrid.ungroupMenuTitle, braveSystemImage: "leo.group.ungroup")
        }
      }
      Section {
        Button {
          withAnimation {
            editMode = .active
          }
        } label: {
          Label(Strings.TabGrid.selectTabsButtonTitle, braveSystemImage: "leo.check.circle-outline")
        }
      }
      Section {
        Menu {
          Button {
            activeShredMode = .selectedTab
            isShredAlertPresented = true
          } label: {
            Text(Strings.TabGrid.shredSelectedTabButtonTitle)
          }
          .disabled(!viewModel.isSelectedTabShredAvailable)
          Button(role: .destructive) {
            activeShredMode = .allTabs
            isShredAlertPresented = true
          } label: {
            Text(Strings.TabGrid.shredAllTabsButtonTitle)
          }
          .disabled(!viewModel.isShredMenuVisible)
        } label: {
          Label(Strings.TabGrid.shredTabsAccessibilityLabel, braveSystemImage: "leo.shred.data")
        }
        .disabled(!viewModel.isShredMenuVisible)
        Button(role: .destructive) {
          // Closing every remaining tab leaves nothing to go back to
          let dismissAfterClose = viewModel.closesAllTabs(in: group)
          viewModel.closeTabs(in: group)
          if dismissAfterClose {
            dismiss()
          }
        } label: {
          Label(Strings.TabGrid.closeGroupTabsMenuTitle, braveSystemImage: "leo.close")
        }
      }
    } label: {
      Label(Strings.TabGrid.groupOptionsAccessibilityLabel, braveSystemImage: "leo.more.vertical")
        .labelStyle(.buttonIconOnly)
    }
    .plainHeaderIconButtonStyle()
    .menuOrder(.fixed)
  }

  private var header: some View {
    HStack(spacing: 12) {
      Group {
        if editMode == .active {
          Button {
            withAnimation {
              editMode = .inactive
            }
          } label: {
            Label(Strings.CancelString, braveSystemImage: "leo.close")
              .labelStyle(.titleOnly)
          }
          .plainHeaderIconButtonStyle()
        } else {
          Button {
            collapse()
          } label: {
            Label(Strings.TabGrid.backToTabsAccessibilityLabel, braveSystemImage: "leo.close")
              .labelStyle(.buttonIconOnly)
          }
          .plainHeaderIconButtonStyle()
        }
      }
      .transition(.blurReplace)
      headerTitle
        .font(.title3.weight(.semibold))
        .foregroundStyle(Color(braveSystemName: .textPrimary))
        .frame(maxWidth: .infinity, alignment: .leading)
        .transition(.blurReplace)
      if !isEditingTitle {
        HStack(spacing: 12) {
          Button {
            viewModel.addTab(in: group)
            DispatchQueue.main.async {
              dismiss()
              didAddTab()
            }
          } label: {
            Label(Strings.TabGrid.newTabAccessibilityLabel, braveSystemImage: "leo.plus.add")
              .labelStyle(.buttonIconOnly)
          }
          .plainHeaderIconButtonStyle()
          optionsMenu
        }
        .selectionModeHidden(editMode == .active)
        // The options button has to stay put while its menu dismisses, or that dismissal draws
        // over whatever replaces it
        .animation(nil, value: editMode)
      }
    }
    .foregroundStyle(Color(braveSystemName: .textSecondary))
    // Icon buttons keep a fixed size, so cap them below the accessibility sizes that push the
    // trailing button off the screen
    .dynamicTypeSize(.xSmall..<DynamicTypeSize.xxxLarge)
    .containerCornerOffset(.leading, sizeToFit: true)
  }

  @ViewBuilder
  private var headerTitle: some View {
    if editMode == .active {
      HStack {
        Text(Strings.TabGrid.selectedTabs)
          .foregroundStyle(Color(braveSystemName: .textPrimary))
        Text(selectedTabs.count, format: .number)
          .foregroundStyle(Color(braveSystemName: .textTertiary))
      }
      .lineLimit(1)
      .accessibilityElement()
    } else if isEditingTitle {
      HStack {
        TextField(Strings.TabGrid.groupNamePlaceholder, text: $title)
          .focused($isTitleFocused)
          .submitLabel(.done)
          .onSubmit {
            isTitleFocused = false
          }
          .onAppear {
            DispatchQueue.main.async {
              isTitleFocused = true
            }
          }
        Button {
          discardTitleEdit = true
          title = viewModel.openGroupTitle
          isTitleFocused = false
          isEditingTitle = false
          viewModel.discardPendingGroup()
        } label: {
          Label(Strings.CancelString, braveSystemImage: "leo.close")
            .labelStyle(.titleOnly)
        }
        .plainHeaderIconButtonStyle()
      }
    } else {
      Text((viewModel.openGroup ?? group).title)
        .lineLimit(1)
        .accessibilityAddTraits(.isHeader)
    }
  }

  /// Shred, Move to Group, and Close for the tabs selected in this group. Each stays disabled until
  /// a tab is selected.
  private var selectionFooter: some View {
    HStack {
      Button {
        activeShredMode = .selectedTabs
        isShredAlertPresented = true
      } label: {
        Label(Strings.TabGrid.shredSelectedTabsButtonTitle, braveSystemImage: "leo.shred.data")
          .labelStyle(.buttonIconOnly)
      }
      .plainToolbarIconButtonStyle()
      .disabled(selectedTabs.isEmpty || !viewModel.isShredAvailableForSelectedTabs(selectedTabs))
      .frame(maxWidth: .infinity, alignment: .leading)

      if viewModel.canGroupTabs {
        moveToGroupFooterMenu
          .frame(maxWidth: .infinity, alignment: .center)
      }

      Button {
        withAnimation {
          let tabsToClose = selectedTabs
          let dismissAfterClose = tabsToClose.count == viewModel.tabs.count
          editMode = .inactive
          viewModel.closeTabs(tabsToClose)
          if dismissAfterClose {
            dismiss()
          }
        }
      } label: {
        Label(Strings.close, braveSystemImage: "leo.close")
          .labelStyle(.buttonIconOnly)
      }
      .filledToolbarIconButtonStyle()
      .disabled(selectedTabs.isEmpty)
      .frame(maxWidth: .infinity, alignment: .trailing)
    }
    .fontWeight(.medium)
    .padding(.horizontal, 16)
    .padding(.vertical, 8)
    .dynamicTypeSize(.xSmall..<DynamicTypeSize.accessibility2)
  }

  /// Moves the selected tabs into another group, or into a new one. Disabled until a tab is selected.
  private var moveToGroupFooterMenu: some View {
    moveToGroupMenu(title: Strings.TabGrid.moveToGroupMenuTitle, tabs: selectedTabs)
      .disabled(selectedTabs.isEmpty)
  }

  private func moveToGroupMenu(title: String, tabs: Set<TabState.ID>) -> some View {
    let items = moveDestinations(for: tabs)
    return Menu {
      if !items.groups.isEmpty {
        Section(title) {
          ForEach(items.groups) { item in
            Button(item.title) {
              item.perform()
            }
          }
        }
      }
      Section {
        Button {
          items.newGroup.perform()
        } label: {
          Label(items.newGroup.title, braveSystemImage: items.newGroup.systemImage ?? "")
        }
      }
    } label: {
      Label(title, braveSystemImage: "leo.folder.exchange")
        .labelStyle(.buttonIconOnly)
    }
    .menuOrder(.fixed)
    .plainToolbarIconButtonStyle()
  }

  /// Groups the tabs can move to, plus creating a new group. Callers supply their own menu label.
  private func moveDestinations(
    for tabIDs: Set<TabState.ID>
  ) -> (
    groups: [GroupMenuItem], newGroup: GroupMenuItem
  ) {
    let groups = viewModel.tabGroups.filter { $0.id != group.id }.map { otherGroup in
      GroupMenuItem(id: otherGroup.id.uuidString, title: otherGroup.title) {
        move(tabIDs, to: otherGroup)
      }
    }
    let newGroup = GroupMenuItem(
      id: "new-group",
      title: Strings.TabGrid.newGroupMenuTitle,
      systemImage: "leo.group.new-tab"
    ) {
      moveToNewGroup(adding: tabIDs)
    }
    return (groups, newGroup)
  }

  private func move(_ tabIDs: Set<TabState.ID>, to otherGroup: TabGroup) {
    withAnimation {
      editMode = .inactive
      selectedTabs = []
    }
    viewModel.addTabs(tabIDs, to: otherGroup)
  }

  /// Opens a new group of the tabs for the user to name. The tabs only move once it is named, and
  /// this group reopens with its selection if the new group is discarded.
  private func moveToNewGroup(adding tabIDs: Set<TabState.ID>) {
    let selection = TabGroupSelection(groupID: group.id, editMode: editMode, tabs: selectedTabs)
    guard viewModel.startNewGroup(adding: tabIDs, from: group) else { return }
    selectionBeforeNewGroup = selection
    withAnimation {
      editMode = .inactive
      selectedTabs = []
    }
  }
}

private struct GroupMenuItem: Identifiable {
  var id: String
  var title: String
  var systemImage: String?
  var perform: () -> Void

  init(id: String, title: String, systemImage: String? = nil, perform: @escaping () -> Void) {
    self.id = id
    self.title = title
    self.systemImage = systemImage
    self.perform = perform
  }
}

extension Animation {
  /// Shorter than the tab transition's 0.4s spring. This animation scales the whole grid.
  fileprivate static let bloomDuration: TimeInterval = 0.25

  fileprivate static var bloomAnimation: Animation {
    .spring(duration: bloomDuration, bounce: 0)
  }
}

extension View {
  fileprivate func selectionModeHidden(_ hidden: Bool) -> some View {
    opacity(hidden ? 0 : 1)
      .allowsHitTesting(!hidden)
      .accessibilityHidden(hidden)
  }
}
