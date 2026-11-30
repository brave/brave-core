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
  @State private var isExpanded = false
  @State private var gridAnimationsEnabled = false
  @State private var expandedFrame: CGRect?
  @State private var editMode: EditMode = .inactive
  @State private var selectedTabs: Set<TabState.ID> = []
  @State private var isShredAlertPresented = false
  @State private var isShredAnimationVisible = false
  @State private var activeShredMode: ActiveShredMode?

  private enum ActiveShredMode: Equatable {
    case selectedTab
    case selectedTabs
    case allTabs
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
      selectedTabList: $selectedTabs,
      selectedGroupList: .constant([])
    )
    // The grid fills the tray. Without this, a group taller than the screen sizes the view to its
    // content and the grow animation aims past the visible area.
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
      expandingBackground
    }
    .edgesIgnoringSafeArea(.vertical)
    .overlay(alignment: .top) {
      header
        .padding(.horizontal, 16)
        .padding(.top, 8)
        .padding(.bottom, 12)
        .onGeometryChange(for: CGFloat.self, of: \.size.height) {
          insets.top = $0
        }
        .contentShape(.rect)
        .animation(nil, value: editMode)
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
    .scaleEffect(isExpanded ? CGSize(width: 1, height: 1) : collapsedScale)
    .offset(isExpanded ? .zero : collapsedOffset)
    .opacity(isExpanded ? 1 : 0)
    .allowsHitTesting(isExpanded)
    // Measured outside the scale. A group taller than the tray used to size this frame to its
    // content, so the grow animation aimed at a rect that extended past the screen.
    .background {
      Color.clear
        .onGeometryChange(for: CGRect.self) {
          $0.frame(in: .global)
        } action: { frame in
          guard expandedFrame == nil, !frame.isEmpty else { return }
          expandedFrame = frame
          guard !isExpanded, !viewModel.isOpenGroupRestored else { return }
          DispatchQueue.main.async {
            withAnimation(.growAnimation) {
              isExpanded = true
            } completion: {
              gridAnimationsEnabled = true
            }
          }
        }
    }
    .onAppear {
      // A restored group is shown right away, without growing out of its tile
      isExpanded = viewModel.isOpenGroupRestored
      gridAnimationsEnabled = viewModel.isOpenGroupRestored
      title = viewModel.openGroupTitle
      if viewModel.consumeNamingRequest() {
        title = ""
        isEditingTitle = true
      }
    }
    .onChange(of: viewModel.openGroupTitle) {
      if !isTitleFocused {
        title = viewModel.openGroupTitle
      }
    }
    .onChange(of: isTitleFocused) {
      if !isTitleFocused {
        if discardTitleEdit {
          discardTitleEdit = false
          title = viewModel.openGroupTitle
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

  private var expandingBackground: some View {
    Color(uiColor: browserColors.tabSwitcherBackground)
      .ignoresSafeArea()
      .clipShape(.rect(cornerRadius: isExpanded ? 0 : 16, style: .continuous))
  }

  /// The scale that shrinks the view down to the size of its group's item
  private var collapsedScale: CGSize {
    guard let source = viewModel.openGroupSourceFrame, let expandedFrame else {
      return CGSize(width: 0.9, height: 0.9)
    }
    return CGSize(
      width: source.width / expandedFrame.width,
      height: source.height / expandedFrame.height
    )
  }

  /// The offset that moves the shrunk view over its group's item
  private var collapsedOffset: CGSize {
    guard let source = viewModel.openGroupSourceFrame, let expandedFrame else { return .zero }
    return CGSize(
      width: source.midX - expandedFrame.midX,
      height: source.midY - expandedFrame.midY
    )
  }

  /// Shrinks the view back into its group's item, then closes it
  private func collapse() {
    commitTitle()
    gridAnimationsEnabled = false
    withAnimation(.growAnimation) {
      isExpanded = false
    } completion: {
      viewModel.closeOpenGroup()
    }
  }

  private func commitTitle() {
    let newTitle = title.trimmingCharacters(in: .whitespacesAndNewlines)
    if newTitle.isEmpty {
      title = viewModel.openGroupTitle
    } else {
      viewModel.renameGroup(group, to: newTitle)
      title = newTitle
    }
  }

  /// Close, close the other tabs in this group, and shred. Same actions a tab has in the tray.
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
    return UIMenu(children: [selectAndShred, closeTabs])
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
          editMode = .active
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
            Text(viewModel.shredSelectedTabMenuTitle)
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
    VStack(alignment: .leading, spacing: 12) {
      HStack(spacing: 12) {
        if editMode == .active {
          Button {
            editMode = .inactive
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
        Spacer()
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
        .selectionModeHidden(editMode == .active)
        optionsMenu
          .selectionModeHidden(editMode == .active)
      }
      .foregroundStyle(Color(braveSystemName: .textSecondary))
      // Icon buttons keep a fixed size, so cap them below the accessibility sizes that push the
      // trailing button off the screen. The corner inset stays on this row. The title sits under
      // it, at the view's own leading padding.
      .dynamicTypeSize(.xSmall..<DynamicTypeSize.xxxLarge)
      .containerCornerOffset(.leading, sizeToFit: true)
      Group {
        if editMode == .active {
          HStack {
            Text(Strings.TabGrid.selectedTabs)
              .foregroundStyle(Color(braveSystemName: .textPrimary))
            Text(selectedTabs.count, format: .number)
              .foregroundStyle(Color(braveSystemName: .textTertiary))
          }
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
            } label: {
              Label(Strings.CancelString, braveSystemImage: "leo.close")
                .labelStyle(.titleOnly)
            }
            .plainHeaderIconButtonStyle()
          }
        } else {
          Text(viewModel.openGroupTitle)
            .lineLimit(1)
            .accessibilityAddTraits(.isHeader)
        }
      }
      .font(.title3.weight(.semibold))
      .foregroundStyle(Color(braveSystemName: .textPrimary))
      .padding(.vertical, 4)
    }
    .dynamicTypeSize(.xSmall..<DynamicTypeSize.accessibility2)
  }

  /// Shred and Close for the tabs selected in this group. Both stay disabled until a tab is selected.
  private var selectionFooter: some View {
    HStack {
      Button {
        activeShredMode = .selectedTabs
        isShredAlertPresented = true
      } label: {
        Label(Strings.TabGrid.shredSelectedTabsButtonTitle, braveSystemImage: "leo.shred.data")
          .lineLimit(1)
          .minimumScaleFactor(0.6)
      }
      .plainToolbarIconButtonStyle(allowsShrinking: true)
      .disabled(selectedTabs.isEmpty || !viewModel.isShredAvailableForSelectedTabs(selectedTabs))
      .frame(maxWidth: .infinity, alignment: .leading)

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
          .lineLimit(1)
          .minimumScaleFactor(0.6)
      }
      .filledToolbarIconButtonStyle(allowsShrinking: true)
      .disabled(selectedTabs.isEmpty)
      .frame(maxWidth: .infinity, alignment: .trailing)
    }
    .fontWeight(.medium)
    .padding(.horizontal, 16)
    .padding(.vertical, 8)
    .dynamicTypeSize(.xSmall..<DynamicTypeSize.accessibility2)
  }
}

extension Animation {
  /// Shorter than the tab transition's 0.4s spring. This animation scales the whole grid.
  fileprivate static var growAnimation: Animation {
    .spring(duration: 0.25, bounce: 0)
  }
}

extension View {
  fileprivate func selectionModeHidden(_ hidden: Bool) -> some View {
    opacity(hidden ? 0 : 1)
      .allowsHitTesting(!hidden)
      .accessibilityHidden(hidden)
  }
}
