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
class TabGridGroupItemViewModel {
  /// How many tab previews a group tile shows
  static let thumbnailCount = 4

  private(set) var title: String = ""
  private(set) var color: TabGroupColor = .grey
  private(set) var tabCount: Int = 0
  private(set) var thumbnails: [UIImage?] = []
  private(set) var isVisible: Bool = false
  var isSelectedInEditMode: Bool = false
  var isPrivateBrowsing: Bool = false

  func configure(with group: TabGroup, tabs: [any TabState]) {
    title = group.title
    color = group.color
    tabCount = tabs.count
    thumbnails = tabs.prefix(Self.thumbnailCount).map(\.screenshot)
    isVisible = tabs.contains(where: \.isVisible)
  }

  func reset() {
    title = ""
    color = .grey
    tabCount = 0
    thumbnails = []
    isVisible = false
    isSelectedInEditMode = false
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
        TabGroupColorDot(color: viewModel.color, size: 10)
          .accessibilityHidden(true)
        Text(viewModel.title)
          .foregroundStyle(Color(braveSystemName: .textPrimary))
          .lineLimit(1)
          .accessibilityValue(
            String.localizedStringWithFormat(Strings.TabGrid.tabsCountFormat, viewModel.tabCount)
          )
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
        editMode?.wrappedValue == .active ? viewModel.isSelectedInEditMode : viewModel.isVisible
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

  private var thumbnailContainer: some View {
    VStack(spacing: 4) {
      HStack(spacing: 4) {
        thumbnail(at: 0)
        thumbnail(at: 1)
      }
      HStack(spacing: 4) {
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
    if index < viewModel.tabCount {
      Color(braveSystemName: .containerBackground)
        .overlay(alignment: .top) {
          if let screenshot = viewModel.thumbnails[safe: index] ?? nil {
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
  var swipeToDeleteGestureState: TabGridItemViewModel.GestureState?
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

    let panGesture = UIPanGestureRecognizer(target: self, action: #selector(handlePan))
    panGesture.delegate = self
    addGestureRecognizer(panGesture)
  }

  @available(*, unavailable)
  required init(coder: NSCoder) {
    fatalError()
  }

  override func prepareForReuse() {
    super.prepareForReuse()
    model.reset()
    swipeToDeleteGestureState = nil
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

extension TabGridGroupCell: UIGestureRecognizerDelegate {
  private func computedOffsetBasedOnRubberBandingResistance(
    distance x: CGFloat,
    constant c: CGFloat = 0.55,
    dimension d: CGFloat
  ) -> CGFloat {
    (x * d * c) / (d + c * x)
  }

  private func project(
    initialVelocity: CGFloat,
    decelerationRate: CGFloat = UIScrollView.DecelerationRate.normal.rawValue
  ) -> CGFloat {
    (initialVelocity / 1000.0) * decelerationRate / (1.0 - decelerationRate)
  }

  /// Same swipe-to-close as a tab cell. Closing a group closes every tab in it.
  @objc private func handlePan(_ pan: UIPanGestureRecognizer) {
    switch pan.state {
    case .began:
      layer.zPosition = 999
      swipeToDeleteGestureState = .init(initialCenter: center)
      let scaleAnimator = UIViewPropertyAnimator(duration: 0.5, dampingRatio: 1)
      scaleAnimator.addAnimations { [self] in
        transform = .init(scaleX: 1.1, y: 1.1)
      }
      scaleAnimator.startAnimation()
    case .changed:
      guard let state = swipeToDeleteGestureState else { return }
      let isRTL = traitCollection.layoutDirection == .rightToLeft
      var translation = pan.translation(in: self).x
      if isRTL {
        translation *= -1
      }
      if translation > 0 {
        translation = computedOffsetBasedOnRubberBandingResistance(
          distance: translation,
          dimension: bounds.width
        )
      }
      center.x = state.initialCenter.x + translation
    case .ended, .cancelled:
      guard let state = swipeToDeleteGestureState else { return }
      let isRTL = traitCollection.layoutDirection == .rightToLeft
      let translation = pan.translation(in: self).x
      let projectedEndTranslation = translation + project(initialVelocity: pan.velocity(in: self).x)
      let willClose =
        isRTL ? projectedEndTranslation > bounds.width : projectedEndTranslation < -bounds.width
      let finalCenter =
        willClose ? -(superview!.bounds.width - bounds.width) / 2 : state.initialCenter.x
      let transformDelta = finalCenter - center.x
      let initialVelocity = CGVector(
        dx: transformDelta.isZero ? 0 : pan.velocity(in: self).x / transformDelta,
        dy: 0
      )
      let centerAnimator = UIViewPropertyAnimator(
        duration: 0.3,
        timingParameters: UISpringTimingParameters(
          dampingRatio: 1,
          initialVelocity: initialVelocity
        )
      )
      centerAnimator.isInterruptible = false
      centerAnimator.addAnimations { [self] in
        center.x = finalCenter
      }
      centerAnimator.addCompletion { [self] _ in
        layer.zPosition = 0
      }
      centerAnimator.startAnimation()
      if !willClose {
        let scaleAnimator = UIViewPropertyAnimator(duration: 0.3, dampingRatio: 1)
        scaleAnimator.addAnimations { [self] in
          transform = .identity
        }
        scaleAnimator.startAnimation()
        swipeToDeleteGestureState = nil
      }
      if willClose {
        DispatchQueue.main.async {
          self.actionHandler?(.closeAllTabs)
        }
      }
    default:
      break
    }
  }

  override func gestureRecognizerShouldBegin(_ gestureRecognizer: UIGestureRecognizer) -> Bool {
    guard let pan = gestureRecognizer as? UIPanGestureRecognizer else { return false }
    let translation = pan.translation(in: pan.view)
    return abs(translation.x) > abs(translation.y)
  }
}
