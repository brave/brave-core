// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import Combine
import Foundation
import Preferences
import Shared
import SnapKit
import UIKit
import Web

protocol TabsBarViewControllerDelegate: AnyObject {
  func tabsBarDidSelectTab(_ tabsBarController: TabsBarViewController, _ tab: some TabState)
  func tabsBarDidChangeReaderModeVisibility(_ isHidden: Bool)
}

class TabsBarViewController: UIViewController {
  private let leftOverflowIndicator = CAGradientLayer()
  private let rightOverflowIndicator = CAGradientLayer()

  weak var delegate: TabsBarViewControllerDelegate?
  private var cancellables: Set<AnyCancellable> = []

  fileprivate lazy var collectionView: UICollectionView = {
    let layout = UICollectionViewFlowLayout()
    layout.scrollDirection = .horizontal
    layout.minimumInteritemSpacing = 0
    layout.minimumLineSpacing = 0

    let view = UICollectionView(frame: CGRect.zero, collectionViewLayout: layout)
    view.showsHorizontalScrollIndicator = false
    view.bounces = false
    view.delegate = self
    view.dataSource = self
    view.allowsSelection = true
    view.decelerationRate = UIScrollView.DecelerationRate.normal
    view.register(TabBarCell.self, forCellWithReuseIdentifier: "TabCell")
    return view
  }()

  private var tabManager: TabManager?
  private var tabList: [any TabState] = []

  init(tabManager: TabManager) {
    self.tabManager = tabManager
    super.init(nibName: nil, bundle: nil)
  }

  required init?(coder aDecoder: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  override func viewDidLoad() {
    super.viewDidLoad()

    collectionView.backgroundColor = view.backgroundColor
    tabManager?.addDelegate(self)

    // Can't get view.frame inside of lazy property, need to put this code here.
    collectionView.frame = view.frame
    (collectionView.collectionViewLayout as? UICollectionViewFlowLayout)?.itemSize = CGSize(
      width: UX.TabsBar.minimumWidth,
      height: view.frame.height
    )
    view.addSubview(collectionView)

    if UIApplication.shared.supportsMultipleScenes {
      collectionView.dragInteractionEnabled = true
      collectionView.dragDelegate = self
      collectionView.dropDelegate = self
    } else {
      let longPressGesture = UILongPressGestureRecognizer(
        target: self,
        action: #selector(handleLongGesture(gesture:))
      )
      longPressGesture.minimumPressDuration = 0.2
      longPressGesture.delaysTouchesBegan = true
      collectionView.addGestureRecognizer(longPressGesture)
    }

    NotificationCenter.default.addObserver(
      self,
      selector: #selector(orientationChanged),
      name: UIDevice.orientationDidChangeNotification,
      object: nil
    )

    collectionView.snp.makeConstraints { make in
      make.edges.equalTo(view)
    }

    updateColors()

    privateModeCancellable = tabManager?.privateBrowsingManager
      .$isPrivateBrowsing
      .removeDuplicates()
      .receive(on: RunLoop.main)
      .sink(receiveValue: { [weak self] isPrivateBrowsing in
        guard let self = self else { return }
        self.updateColors()
      })

    registerForTraitChanges([UITraitUserInterfaceStyle.self]) { (self: Self, _) in
      // Updates overflow colors which use CGColor's
      self.overflowIndicators()
    }
  }

  override func viewDidAppear(_ animated: Bool) {
    super.viewDidAppear(animated)

    updateOverflowIndicatorsLayout()
  }

  private var privateModeCancellable: AnyCancellable?
  private func updateColors() {
    let browserColors: any BrowserColors =
      tabManager?.privateBrowsingManager.browserColors ?? .standard
    view.backgroundColor = browserColors.tabBarTabBackground
    collectionView.backgroundColor = view.backgroundColor
  }

  override func viewWillAppear(_ animated: Bool) {
    super.viewWillAppear(animated)

    // Updating tabs here is especially handy when tabs are reordered from the tab tray.
    updateData()
  }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()

    updateOverflowIndicatorsLayout()
  }

  deinit {
    NotificationCenter.default.removeObserver(self)
  }

  override func viewWillTransition(
    to size: CGSize,
    with coordinator: UIViewControllerTransitionCoordinator
  ) {
    super.viewWillTransition(to: size, with: coordinator)

    // ensure the selected tab is visible after rotations
    if let index = tabManager?.currentDisplayedIndex {
      let indexPath = IndexPath(item: index, section: 0)
      // since bouncing is disabled, centering horizontally
      // will not overshoot the edges for the bookend tabs
      collectionView.scrollToItem(at: indexPath, at: .centeredHorizontally, animated: false)
    }

    DispatchQueue.main.asyncAfter(deadline: .now() + 0.1) {
      self.reloadDataAndRestoreSelectedTab()
    }
  }

  @objc func orientationChanged() {
    overflowIndicators()
  }

  func updateData(reloadingCollectionView: Bool = true) {
    // Don't waste time/resources updating data when we're in the middle of a restore or bulk delete
    guard let tabManager = tabManager, !tabManager.isRestoring && !tabManager.isBulkDeleting else {
      return
    }

    tabList = tabManager.tabsForTabBar

    overflowIndicators()

    if reloadingCollectionView {
      reloadDataAndRestoreSelectedTab()
    }
  }

  func updateSelectedTabTitle() {
    guard let selectedTabIndex = selectedTabIndexPath,
      let tab = tabList[safe: selectedTabIndex.row]
    else { return }
    if let cell = collectionView.cellForItem(at: selectedTabIndex) as? TabBarCell {
      cell.titleLabel.text = tab.displayTitle
    }
  }

  func reloadDataAndRestoreSelectedTab(isAnimated: Bool? = nil) {
    collectionView.reloadData()

    guard let tabManager = tabManager, let selectedTabIndex = selectedTabIndexPath else {
      return
    }

    var scrollTabsBarAnimated = !tabManager.isRestoring

    if let isAnimated = isAnimated {
      scrollTabsBarAnimated = isAnimated
    }

    if selectedTabIndex.row < tabList.count {
      collectionView.selectItem(
        at: selectedTabIndex,
        animated: scrollTabsBarAnimated,
        scrollPosition: .centeredHorizontally
      )
    }
  }

  private var selectedTabIndexPath: IndexPath? {
    guard let tabManager = tabManager, let selectedTab = tabManager.selectedTab,
      let selectedIndex = tabList.firstIndex(where: { $0 === selectedTab })
    else { return nil }

    return IndexPath(row: selectedIndex, section: 0)
  }

  @objc func handleLongGesture(gesture: UILongPressGestureRecognizer) {
    switch gesture.state {
    case .began:
      guard
        let selectedIndexPath = collectionView.indexPathForItem(
          at: gesture.location(in: self.collectionView)
        )
      else {
        break
      }

      // _UIDragSnappingFeedbackGenerator will occasionally throw an exception that its "already being
      // interacted with" without explicitly ending the interactive movement on begin
      collectionView.endInteractiveMovement()
      Task.delayed(bySeconds: 0.1) { @MainActor in
        self.collectionView.beginInteractiveMovementForItem(at: selectedIndexPath)
      }
    case .changed:
      if let gestureView = gesture.view {
        var location = gesture.location(in: gestureView)
        location.y = gestureView.center.y  // Lock y
        collectionView.updateInteractiveMovementTargetPosition(location)
      }
    case .ended:
      collectionView.endInteractiveMovement()
    default:
      collectionView.cancelInteractiveMovement()
    }
  }

  private func tabOverflowWidth(_ tabCount: Int) -> CGFloat {
    let overflow = CGFloat(tabCount) * UX.TabsBar.minimumWidth - collectionView.frame.width
    return max(overflow, 0)
  }

  private func updateOverflowIndicatorsLayout() {
    let offset = Float(collectionView.contentOffset.x)
    let startFade = Float(30)
    leftOverflowIndicator.opacity = min(1, offset / startFade)

    // all the way scrolled right
    let offsetFromRight =
      collectionView.contentSize.width - CGFloat(offset) - collectionView.frame.width
    rightOverflowIndicator.opacity = min(1, Float(offsetFromRight) / startFade)
  }

  fileprivate func overflowIndicators() {
    addScrollHint(for: .leftSide, maskLayer: leftOverflowIndicator)
    addScrollHint(for: .rightSide, maskLayer: rightOverflowIndicator)
    updateOverflowIndicatorsLayout()
  }

  private enum HintSide { case leftSide, rightSide }

  private func addScrollHint(for side: HintSide, maskLayer: CAGradientLayer) {
    maskLayer.removeFromSuperlayer()

    guard
      let barsColor = collectionView.backgroundColor?.resolvedColor(with: traitCollection)
        ?? view.backgroundColor
    else {
      // If not setup now, will be at some point, and then this can be flushed
      return
    }
    let colors = [barsColor.withAlphaComponent(0).cgColor, barsColor.cgColor]

    let locations = [0.9, 1.0]
    maskLayer.startPoint = CGPoint(x: side == .rightSide ? 0 : 1.0, y: 0.5)
    maskLayer.endPoint = CGPoint(x: side == .rightSide ? 1.0 : 0, y: 0.5)
    maskLayer.opacity = 0
    maskLayer.colors = colors
    maskLayer.locations = locations as [NSNumber]
    maskLayer.bounds = CGRect(
      x: 0,
      y: 0,
      width: collectionView.frame.width,
      height: UX.TabsBar.height
    )
    maskLayer.anchorPoint = CGPoint.zero
    // you must add the mask to the root view, not the scrollView, otherwise the masks will move as the user scrolls!
    view.layer.addSublayer(maskLayer)
  }
}

// MARK: - UIScrollViewDelegate
extension TabsBarViewController: UIScrollViewDelegate {
  func scrollViewDidScroll(_ scrollView: UIScrollView) {
    updateOverflowIndicatorsLayout()
  }
}

// MARK: - UICollectionViewDelegate
extension TabsBarViewController: UICollectionViewDelegate {
  func collectionView(_ collectionView: UICollectionView, didSelectItemAt indexPath: IndexPath) {
    if let tab = tabList[safe: indexPath.row] {
      delegate?.tabsBarDidSelectTab(self, tab)
    }
  }

  func collectionView(
    _ collectionView: UICollectionView,
    didEndDisplaying cell: UICollectionViewCell,
    forItemAt indexPath: IndexPath
  ) {
    // Check if it is last item in the row and refresh indicators
    if indexPath.row == tabList.count - 1 {
      updateOverflowIndicatorsLayout()
    }
  }
}

// MARK: - UICollectionViewDelegateFlowLayout
extension TabsBarViewController: UICollectionViewDelegateFlowLayout {
  func collectionView(
    _ collectionView: UICollectionView,
    layout collectionViewLayout: UICollectionViewLayout,
    sizeForItemAt indexPath: IndexPath
  ) -> CGSize {
    let tabCount = CGFloat(tabList.count)

    if tabCount < 1 { return CGSize.zero }
    if tabCount == 1 { return collectionView.frame.size }

    let tabsAndButtonWidth = tabCount * UX.TabsBar.minimumWidth
    if tabsAndButtonWidth < collectionView.frame.width {
      let maxWidth = collectionView.frame.width / tabCount
      return CGSize(width: maxWidth, height: view.frame.height)
    }

    return CGSize(width: UX.TabsBar.minimumWidth, height: view.frame.height)
  }
}

// MARK: - UICollectionViewDataSource

extension TabsBarViewController: UICollectionViewDataSource {

  func collectionView(
    _ collectionView: UICollectionView,
    numberOfItemsInSection section: Int
  ) -> Int {
    return tabList.count
  }

  func collectionView(
    _ collectionView: UICollectionView,
    canMoveItemAt indexPath: IndexPath
  ) -> Bool {
    return true
  }

  func collectionView(
    _ collectionView: UICollectionView,
    cellForItemAt indexPath: IndexPath
  ) -> UICollectionViewCell {
    guard
      let cell = collectionView.dequeueReusableCell(withReuseIdentifier: "TabCell", for: indexPath)
        as? TabBarCell
    else { return UICollectionViewCell() }
    guard let tab = tabList[safe: indexPath.row] else { return cell }

    cell.tabManager = tabManager
    cell.tab = tab
    cell.groupColor = tabManager?.tabGroup(for: tab)?.color
    cell.titleLabel.text = tab.displayTitle
    cell.currentIndex = indexPath.row
    cell.configure()

    cell.closeTabCallback = { [weak self] tab in
      guard let self, let tabManager = self.tabManager else { return }

      self.delegate?.tabsBarDidChangeReaderModeVisibility(true)

      // Add the tab information to recently closed before removing
      tabManager.addTabToRecentlyClosed(tab)
      tabManager.removeTab(tab)

      // removeTab already selected the next tab from the full list. The bar may now show a
      // different group, so that old index is not a position in the new list.
      self.updateData(reloadingCollectionView: false)
      self.reloadDataAndRestoreSelectedTab(isAnimated: false)
      self.updateOverflowIndicatorsLayout()
    }

    return cell
  }
}

// MARK: - UICollectionViewDragDelegate

extension TabsBarViewController: UICollectionViewDragDelegate, UICollectionViewDropDelegate {
  func collectionView(
    _ collectionView: UICollectionView,
    itemsForBeginning session: UIDragSession,
    at indexPath: IndexPath
  ) -> [UIDragItem] {
    guard let tab = tabList[safe: indexPath.row],
      let windowId = tabManager?.windowId
    else {
      return []
    }

    let userActivity = NSUserActivity(activityType: BrowserState.sceneId).then {
      $0.addUserInfoEntries(from: [
        "TabID": tab.id.uuidString,
        "TabWindowID": windowId.uuidString,
        "isPrivate": tab.isPrivate,
      ])
    }

    let itemProvider = NSItemProvider(object: userActivity)
    itemProvider.registerObject(userActivity, visibility: .all)
    return [UIDragItem(itemProvider: itemProvider)]
  }

  func collectionView(
    _ collectionView: UICollectionView,
    performDropWith coordinator: UICollectionViewDropCoordinator
  ) {
    let destinationIndexPath: IndexPath

    if let indexPath = coordinator.destinationIndexPath {
      destinationIndexPath = indexPath
    } else {
      let section = max(collectionView.numberOfSections - 1, 0)
      let row = collectionView.numberOfItems(inSection: section)
      destinationIndexPath = IndexPath(row: max(row - 1, 0), section: section)
    }

    if coordinator.proposal.operation == .move {
      guard let item = coordinator.items.first else { return }

      // TODO: Figure out how to get the item here from other Brave scene...
      // LocalObject is nil because the tab is in another process? :S
      if let sourceIndexPath = item.sourceIndexPath {
        guard let manager = tabManager, let fromTab = tabList[safe: sourceIndexPath.row],
          let toTab = tabList[safe: destinationIndexPath.row]
        else { return }

        // Find original from/to index... we need to target the full list not partial.
        let tabs = manager.tabsForCurrentMode
        guard let to = tabs.firstIndex(where: { $0 === toTab }) else { return }

        manager.moveTab(fromTab, toIndex: to)
        updateData(reloadingCollectionView: false)
        collectionView.moveItem(at: sourceIndexPath, to: destinationIndexPath)
        collectionView.reloadSections(IndexSet(integer: 0))  // Updates selection states
        guard let selectedTab = tabList[safe: destinationIndexPath.row] else { return }
        manager.selectTab(selectedTab)
      }

      _ = coordinator.drop(item.dragItem, toItemAt: destinationIndexPath)
      reloadDataAndRestoreSelectedTab()
    }
  }

  func collectionView(
    _ collectionView: UICollectionView,
    dropSessionDidUpdate session: UIDropSession,
    withDestinationIndexPath destinationIndexPath: IndexPath?
  ) -> UICollectionViewDropProposal {
    return .init(operation: .move, intent: .insertAtDestinationIndexPath)
  }

  func collectionView(
    _ collectionView: UICollectionView,
    moveItemAt sourceIndexPath: IndexPath,
    to destinationIndexPath: IndexPath
  ) {
    guard let manager = tabManager, let fromTab = tabList[safe: sourceIndexPath.row],
      let toTab = tabList[safe: destinationIndexPath.row]
    else { return }

    // Find original from/to index... we need to target the full list not partial.
    let tabs = manager.tabsForCurrentMode
    guard let to = tabs.firstIndex(where: { $0 === toTab }) else { return }

    manager.moveTab(fromTab, toIndex: to)
    updateData()

    // Reconfiguring the drag and drop cells before selecting
    reconfigureCellSelection(
      sourceIndexPath: sourceIndexPath,
      destinationIndexPath: destinationIndexPath
    )
    updateOverflowIndicatorsLayout()

    guard let selectedTab = tabList[safe: destinationIndexPath.row] else { return }
    manager.selectTab(selectedTab)
  }

  func reconfigureCellSelection(sourceIndexPath: IndexPath, destinationIndexPath: IndexPath? = nil)
  {
    let sourceCell = collectionView.cellForItem(at: sourceIndexPath) as? TabBarCell
    let destinationCell = collectionView.cellForItem(at: sourceIndexPath) as? TabBarCell

    sourceCell?.resetConfiguration()
    destinationCell?.resetConfiguration()
  }
}

// MARK: - TabManagerDelegate

extension TabsBarViewController: TabManagerDelegate {
  func tabManager(
    _ tabManager: TabManager,
    didSelectedTabChange selected: (any TabState)?,
    previous: (any TabState)?
  ) {
    assert(Thread.current.isMainThread)
    updateData()
    delegate?.tabsBarDidChangeReaderModeVisibility(false)
  }

  func tabManager(_ tabManager: TabManager, didAddTab tab: some TabState) {
    updateData()
  }

  func tabManager(_ tabManager: TabManager, didRemoveTab tab: some TabState) {
    assert(Thread.current.isMainThread)
    updateData()
  }

  func tabManagerDidRestoreTabs(_ tabManager: TabManager) {
    assert(Thread.current.isMainThread)
    updateData()
  }

  func tabManagerDidRemoveAllTabs(_ tabManager: TabManager, toast: ButtonToast?) {
    updateData()
  }

  func tabManagerDidAddTabs(_ tabManager: TabManager) {
    assert(Thread.current.isMainThread)
    updateData()
  }

  func tabManagerDidChangeTabGroups(_ tabManager: TabManager) {
    assert(Thread.current.isMainThread)
    updateData()
  }
}
