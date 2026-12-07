// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveStrings
import DesignSystem
import Shared
import SwiftUI
import UIKit
import Web

@Observable
class TabGridGroupItemViewModel: TabObserver {
  private(set) var group: TabGroup?
  private(set) var tabs: [any TabState] = []
  /// The tabs' screenshots. A tab is screenshotted again without its observers being told, so this
  /// is kept up to date from `TabBrowserData.screenshotDidChangeNotification` instead.
  private(set) var screenshots: [TabState.ID: UIImage] = [:]
  /// Whether one of the tabs is the one shown in the browser
  private(set) var containsSelectedTab: Bool = false
  var isSelectedInEditMode: Bool = false
  var isPrivateBrowsing: Bool = false

  @ObservationIgnored
  private var screenshotObserver: NSObjectProtocol?

  init() {
    screenshotObserver = NotificationCenter.default.addObserver(
      forName: TabBrowserData.screenshotDidChangeNotification,
      object: nil,
      queue: .main
    ) { [weak self] notification in
      guard let tab = notification.object as? any TabState else { return }
      self?.updateScreenshot(of: tab)
    }
  }

  deinit {
    if let screenshotObserver {
      NotificationCenter.default.removeObserver(screenshotObserver)
    }
    tabs.forEach { $0.removeObserver(self) }
  }

  var title: String {
    group?.title ?? ""
  }

  func configure(with group: TabGroup, tabs: [any TabState]) {
    self.tabs.forEach { $0.removeObserver(self) }
    self.group = group
    self.tabs = tabs
    tabs.forEach { $0.addObserver(self) }
    screenshots = Dictionary(
      tabs.compactMap { tab in tab.screenshot.map { (tab.id, $0) } },
      uniquingKeysWith: { first, _ in first }
    )
    containsSelectedTab = tabs.contains(where: \.isVisible)
  }

  func reset() {
    tabs.forEach { $0.removeObserver(self) }
    group = nil
    tabs = []
    screenshots = [:]
    containsSelectedTab = false
    isSelectedInEditMode = false
  }

  private func updateScreenshot(of tab: any TabState) {
    guard tabs.contains(where: { $0 === tab }) else { return }
    screenshots[tab.id] = tab.screenshot
  }

  func tabWasShown(_ tab: some TabState) {
    containsSelectedTab = true
  }

  func tabWasHidden(_ tab: some TabState) {
    containsSelectedTab = tabs.contains(where: \.isVisible)
  }

  func tabWillBeDestroyed(_ tab: some TabState) {
    tab.removeObserver(self)
  }
}

struct TabGridGroupItemView: View {
  @Environment(\.editMode) private var editMode

  enum Action {
    case ungroup
    case closeAllTabs
  }

  var viewModel: TabGridGroupItemViewModel
  var actionHandler: (Action) -> Void

  var browserColors: BrowserColors {
    viewModel.isPrivateBrowsing ? .privateMode : .standard
  }

  var body: some View {
    VStack(spacing: 0) {
      HStack(spacing: 6) {
        Text(viewModel.title)
          .foregroundStyle(Color(braveSystemName: .textPrimary))
          .lineLimit(1)
        Spacer()
        if editMode?.wrappedValue == .active {
          let isSelected = viewModel.isSelectedInEditMode
          Image(braveSystemName: isSelected ? "leo.checkbox.checked" : "leo.checkbox.unchecked")
            .foregroundStyle(Color(braveSystemName: isSelected ? .iconInteractive : .iconDefault))
            .imageScale(.large)
        } else {
          optionsMenu
        }
      }
      .padding(8)
      .font(.caption2.weight(.semibold))
      thumbnailContainer
    }
    .padding(4)
    .overlay {
      // In selection mode the border marks the selection. Outside of it, it marks the group that
      // contains the current tab.
      let showsBorder =
        editMode?.wrappedValue == .active
        ? viewModel.isSelectedInEditMode : viewModel.containsSelectedTab
      if showsBorder {
        ContainerRelativeShape().strokeBorder(
          Color(uiColor: browserColors.tabSwitcherSelectedCellBorder),
          lineWidth: 1.5
        )
      }
    }
    .background(
      Color(uiColor: browserColors.tabSwitcherCellBackground)
        .shadow(.drop(color: Color(braveSystemName: .elevationSecondary), radius: 4, x: 0, y: 1))
        .shadow(.drop(color: Color(braveSystemName: .elevationPrimary), radius: 0, x: 0, y: 1)),
      in: .containerRelative
    )
    .containerShape(.rect(cornerRadius: 16, style: .continuous))
    .dynamicTypeSize(.xSmall..<DynamicTypeSize.accessibility1)
    // One element, as a tab tile is. The options menu is offered as actions instead.
    .accessibilityElement(children: .ignore)
    .accessibilityLabel(viewModel.title)
    .accessibilityValue(
      String.localizedStringWithFormat(Strings.TabGrid.tabsCountFormat, viewModel.tabs.count)
    )
    .accessibilityAddTraits(.isButton)
    .accessibilityAddTraits(
      editMode?.wrappedValue == .active && viewModel.isSelectedInEditMode ? .isSelected : []
    )
    .accessibilityAction(named: Text(Strings.TabGrid.ungroupMenuTitle)) {
      actionHandler(.ungroup)
    }
    .accessibilityAction(named: Text(Strings.TabGrid.closeGroupTabsMenuTitle)) {
      actionHandler(.closeAllTabs)
    }
  }

  private var optionsMenu: some View {
    Menu {
      Button {
        actionHandler(.ungroup)
      } label: {
        Label(Strings.TabGrid.ungroupMenuTitle, braveSystemImage: "leo.group.ungroup")
      }
      Button(role: .destructive) {
        actionHandler(.closeAllTabs)
      } label: {
        Label(Strings.TabGrid.closeGroupTabsMenuTitle, braveSystemImage: "leo.close")
      }
    } label: {
      Label(Strings.TabGrid.groupOptionsAccessibilityLabel, braveSystemImage: "leo.close")
        .labelStyle(.iconOnly)
        .imageScale(.large)
        .foregroundStyle(Color(braveSystemName: .iconDefault))
    }
  }

  /// Previews of the group's first four tabs
  private var thumbnailContainer: some View {
    Grid(horizontalSpacing: 4, verticalSpacing: 4) {
      GridRow {
        thumbnail(at: 0)
        thumbnail(at: 1)
      }
      GridRow {
        thumbnail(at: 2)
        thumbnail(at: 3)
      }
    }
    .padding(4)
    .frame(maxWidth: .infinity, maxHeight: .infinity)
    .background(
      Color(braveSystemName: .containerDisabled),
      in: .rect(cornerRadius: 12, style: .continuous)
    )
  }

  @ViewBuilder
  private func thumbnail(at index: Int) -> some View {
    if let tab = viewModel.tabs[safe: index] {
      Color(braveSystemName: .containerBackground)
        .overlay(alignment: .top) {
          if let screenshot = viewModel.screenshots[tab.id] {
            Image(uiImage: screenshot)
              .resizable()
              .aspectRatio(contentMode: .fill)
          }
        }
        // 12pt container radius, inset by the 4pt padding, so the thumbnail corners stay concentric
        .clipShape(.rect(cornerRadius: 8, style: .continuous))
    } else {
      Color.clear
    }
  }
}

class TabGridGroupCell: UICollectionViewCell {
  let model: TabGridGroupItemViewModel = .init()
  var actionHandler: ((TabGridGroupItemView.Action) -> Void)?
  /// Closing a group by swipe closes every tab in it
  private(set) lazy var swipeToClose = SwipeToCloseInteraction { [unowned self] in
    actionHandler?(.closeAllTabs)
  }
  var isPrivateBrowsing: Bool = false {
    didSet {
      model.isPrivateBrowsing = isPrivateBrowsing
    }
  }

  override init(frame: CGRect) {
    super.init(frame: .zero)

    contentConfiguration = UIHostingConfiguration {
      TabGridGroupItemView(
        viewModel: model,
        actionHandler: { [unowned self] in
          actionHandler?($0)
        }
      )
    }
    .margins(.all, 0)

    addInteraction(swipeToClose)
  }

  @available(*, unavailable)
  required init(coder: NSCoder) {
    fatalError()
  }

  override func prepareForReuse() {
    super.prepareForReuse()
    model.reset()
    swipeToClose.reset()
    transform = .identity
  }

  func setIsDropTarget(_ isDropTarget: Bool) {
    UIView.animate(
      withDuration: 0.25,
      delay: 0,
      usingSpringWithDamping: 1,
      initialSpringVelocity: 0,
      options: [.beginFromCurrentState, .allowUserInteraction]
    ) {
      self.transform = isDropTarget ? .init(scaleX: 1.05, y: 1.05) : .identity
    }
    layer.zPosition = isDropTarget ? 1 : 0
  }

  override var isSelected: Bool {
    didSet {
      model.isSelectedInEditMode = isSelected
    }
  }

  func configure(with group: TabGroup, tabs: [any TabState]) {
    model.configure(with: group, tabs: tabs)
    model.isSelectedInEditMode = isSelected
  }
}
