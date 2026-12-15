// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import CoreData
import Data
import DesignSystem
import Favicon
import Growth
import Preferences
import Shared
import SwiftUI
import Then
import UIKit

// MARK: - SearchViewControllerDelegate

protocol SearchViewControllerDelegate: AnyObject {
  func searchViewController(
    _ searchViewController: SearchViewController,
    didSubmit query: String,
    braveSearchPromotion: Bool
  )
  func searchViewController(
    _ searchViewController: SearchViewController,
    didSubmitAIChat query: String
  )
  func searchViewController(_ searchViewController: SearchViewController, didSelectURL url: URL)
  func searchViewController(
    _ searchViewController: SearchViewController,
    didSelectOpenTab tabInfo: (id: UUID?, url: URL)
  )
  func searchViewController(
    _ searchViewController: SearchViewController,
    didSelectPlaylistItem item: PlaylistItem
  )
  func searchViewController(
    _ searchViewController: SearchViewController,
    didLongPressSuggestion suggestion: String
  )
  func presentQuickSearchEnginesViewController()
  func searchViewController(
    _ searchViewController: SearchViewController,
    didHighlightText text: String,
    search: Bool
  )
  func searchViewController(
    _ searchViewController: SearchViewController,
    shouldFindInPage query: String
  )
  func searchViewControllerAllowFindInPage() -> Bool

  /// Whether the selected tab has pending widget search attribution (Brave Search `source=ios-widget`).
  func searchViewControllerHasPendingWidgetSearchAttribution(
    _ searchViewController: SearchViewController
  ) -> Bool
}

class SearchCompositionalLayout: UICollectionViewCompositionalLayout {
  let browserColors: BrowserColors

  init(
    browserColors: BrowserColors,
    sectionProvider: @escaping UICollectionViewCompositionalLayoutSectionProvider,
    configuration: UICollectionViewCompositionalLayoutConfiguration
  ) {
    self.browserColors = browserColors
    super.init(sectionProvider: sectionProvider, configuration: configuration)
    self.register(
      TopSitesSectionBackgroundView.self,
      forDecorationViewOfKind: "background_with_header"
    )
    self.register(
      SearchSectionBackgroundView.self,
      forDecorationViewOfKind: "background_plain"
    )
  }

  @available(*, unavailable)
  required init?(coder: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  override func layoutAttributesForElements(
    in rect: CGRect
  ) -> [UICollectionViewLayoutAttributes]? {
    guard let attributes = super.layoutAttributesForElements(in: rect) else { return nil }

    var modifiedAttributes: [UICollectionViewLayoutAttributes] = []

    for attr in attributes {
      if let indexPath = attr.indexPath as IndexPath? {
        if attr.representedElementKind == "background_with_header" {
          let customAttr = TopSitesSectionBackgroundLayoutAttribute(
            forDecorationViewOfKind: "background_with_header",
            with: indexPath
          )
          customAttr.frame = attr.frame
          customAttr.zIndex = attr.zIndex
          customAttr.backgroundColour =
            browserColors.favoritesAndSearchScreenSectionBackground
          customAttr.groupBackgroundColour =
            browserColors.favoritesAndSearchScreenSectionGroupBackground
          modifiedAttributes.append(customAttr)
        } else if attr.representedElementKind == "background_plain" {
          let customAttr = SearchSectionBackgroundLayoutAttribute(
            forDecorationViewOfKind: "background_plain",
            with: indexPath
          )
          customAttr.frame = attr.frame
          customAttr.zIndex = attr.zIndex
          customAttr.backgroundColour =
            browserColors.favoritesAndSearchScreenSectionBackground
          customAttr.groupBackgroundColour =
            browserColors.favoritesAndSearchScreenSectionGroupBackground
          modifiedAttributes.append(customAttr)
        } else {
          modifiedAttributes.append(attr)
        }
      } else {
        modifiedAttributes.append(attr)
      }
    }

    return modifiedAttributes
  }
}

// MARK: - SearchViewController

public class SearchViewController: UIViewController, LoaderListener {

  // MARK: ReuseIdentifier

  private struct SupplementaryViewReuseIdentifier {
    static let inYourDeviceSectionFooterIdentifer =
      "in_your_device_footer"
    static let searchHeaderIdentifier = "search_header"
  }

  private struct CollectionViewCellReuseIdentifier {
    static let searchOptinSeparatorCellIdentifier = "search_optin_separator"
  }

  // MARK: NSCollectionLayoutDecorationItemElementKind

  private struct CollectionLayoutDecorationItemElementKind {
    static let backgroundWithHeader = "background_with_header"
    static let backgroundPlain = "background_plain"
  }

  // MARK: Properties

  // UI Properties
  private let layoutConfig = UICollectionViewCompositionalLayoutConfiguration().then {
    $0.interSectionSpacing = 8.0
  }
  private lazy var compositionalLayout = SearchCompositionalLayout(
    browserColors: browserColors,
    sectionProvider: { [weak self] sectionIndex, _ in
      guard let self else { return nil }
      let section = self.availableSections[sectionIndex]
      switch section {
      case .searchSuggestionsOptIn:
        return self.searchSuggestionOptinLayoutSection()
      case .searchSuggestions, .findInPage, .openTabsAndHistoryAndBookmarks:
        return self.searchLayoutSection(
          headerEnabled: section != .searchSuggestions,
          footerEnabled: section == .openTabsAndHistoryAndBookmarks
        )
      case .braveSearchPromotion:
        return self.braveSearchPromotionLayoutSection()
      }
    },
    configuration: layoutConfig
  )
  lazy var collectionView = UICollectionView(
    frame: .zero,
    collectionViewLayout: compositionalLayout
  )
  private let backgroundView = UIView()
  // The quick search row sits at the bottom of the screen, pinned above the keyboard. The hairline
  // is owned by `view` rather than the row so it can draw outside the row's bounds.
  private let quickSearchSeparator = UIView.separatorLine
  private lazy var quickSearchHostingController = UIHostingController(
    rootView: makeQuickSearchView()
  )

  private lazy var suggestionLongPressGesture = UILongPressGestureRecognizer(
    target: self,
    action: #selector(onSuggestionLongPressed(_:))
  )

  weak var searchDelegate: SearchViewControllerDelegate?

  var isUsingBottomBar: Bool = false {
    didSet {
      if !dataSource.isAIChatAvailable && !dataSource.hasQuickSearchEngines {
        layoutCollectionView()
      } else {
        layoutQuickSearchView()
      }
    }
  }

  let dataSource: SearchSuggestionDataSource
  let playlistFRC: NSFetchedResultsController<PlaylistItem>?
  public static var userAgent: String?
  private var browserColors: any BrowserColors
  private var allSiteData = [Site]() {
    didSet {
      updateAvailableOnYourDeviceItems()
    }
  }
  private var showAllSiteData: Bool = false
  private var isSiteDataShowMoreAvailable: Bool {
    availableOnYourDeviceItems.count < allOnYourDeviceItems.count
  }
  private struct OnYourDeviceItem {
    private(set) var site: Site?
    private(set) var playlistItem: PlaylistItem?
    var sortReferenceDate: Date? {
      return site?.dateAdded ?? playlistItem?.dateAdded ?? nil
    }

    init(site: Site) {
      self.site = site
    }

    init(playlistItem: PlaylistItem) {
      self.playlistItem = playlistItem
    }
  }
  private var allOnYourDeviceItems: [OnYourDeviceItem] = []
  private var availableOnYourDeviceItems: [OnYourDeviceItem] {
    if showAllSiteData {
      return allOnYourDeviceItems
    } else {
      return Array(allOnYourDeviceItems.prefix(5))
    }
  }

  private func updateAvailableOnYourDeviceItems() {
    let playlistItems = playlistFRC?.fetchedObjects ?? []
    let result =
      allSiteData.map { OnYourDeviceItem(site: $0) }
      + playlistItems.map { OnYourDeviceItem(playlistItem: $0) }
    allOnYourDeviceItems = result.sorted(by: {
      if let lhsSortReferenceDate = $0.sortReferenceDate,
        let rhsSortReferenceDate = $1.sortReferenceDate
      {
        return lhsSortReferenceDate > rhsSortReferenceDate
      } else if let _ = $0.playlistItem {
        return true
      }
      return false
    })
    collectionView.reloadData()
  }

  private var availableSections: [SearchSuggestionDataSource.SearchListSection] {
    var result = [SearchSuggestionDataSource.SearchListSection]()

    if !dataSource.isPrivate
      && dataSource.searchEngines?.shouldShowSearchSuggestionsOptIn == true
    {
      result.append(.searchSuggestionsOptIn)
    } else {
      result.append(.searchSuggestions)
    }

    if dataSource.braveSearchPromotionAvailable {
      result.append(.braveSearchPromotion)
    }

    if let sd = searchDelegate, sd.searchViewControllerAllowFindInPage() {
      result.append(.findInPage)
    }
    if !Preferences.Search.showBrowserSuggestions.value {
    } else if Preferences.Privacy.privateBrowsingOnly.value
      && dataSource.searchEngines?.shouldShowSearchSuggestions == false
    {
    } else if !availableOnYourDeviceItems.isEmpty {
      result.append(.openTabsAndHistoryAndBookmarks)
    }

    return result
  }

  // MARK: Lifecycle

  init(with dataSource: SearchSuggestionDataSource, browserColors: some BrowserColors) {
    self.dataSource = dataSource
    self.browserColors = browserColors
    self.playlistFRC = dataSource.isPlaylistAvailable ? PlaylistItem.frc() : nil

    super.init(nibName: nil, bundle: nil)

    dataSource.delegate = self

    collectionView.do {
      $0.register(UICollectionViewCell.self, forCellWithReuseIdentifier: "search_optin_separator")
      $0.register(SearchActionsCell.self)
      $0.register(SearchSuggestionCell.self)
      $0.register(SearchFindInPageCell.self)
      $0.register(SearchOnYourDeviceCell.self)
      $0.register(
        SearchSectionHeaderView.self,
        forSupplementaryViewOfKind: UICollectionView.elementKindSectionHeader,
        withReuseIdentifier: SupplementaryViewReuseIdentifier.searchHeaderIdentifier
      )
      $0.register(
        TopSitesRecentSearchFooterView.self,
        forSupplementaryViewOfKind: UICollectionView.elementKindSectionFooter,
        withReuseIdentifier: SupplementaryViewReuseIdentifier.inYourDeviceSectionFooterIdentifer
      )
      $0.alwaysBounceVertical = true
      $0.backgroundColor = .clear
      $0.delegate = self
      $0.dataSource = self
      $0.keyboardDismissMode = .interactive
      $0.addGestureRecognizer(suggestionLongPressGesture)
      $0.contentInset = .init(top: 8, left: 0, bottom: 8, right: 0)
    }
  }

  required init?(coder aDecoder: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  deinit {
    NotificationCenter.default.removeObserver(self, name: .dynamicFontChanged, object: nil)
  }

  public override func viewSafeAreaInsetsDidChange() {
    super.viewSafeAreaInsetsDidChange()
    if !dataSource.isAIChatAvailable && !dataSource.hasQuickSearchEngines {
      layoutCollectionView()
    } else {
      layoutQuickSearchView()
    }
  }

  override public func viewDidLoad() {
    super.viewDidLoad()

    view.addSubview(backgroundView)
    view.addSubview(collectionView)

    backgroundView.snp.makeConstraints {
      $0.edges.equalToSuperview()
    }

    backgroundView.backgroundColor = browserColors.favoritesAndSearchScreenBackground

    setupQuickSearchViewIfNeeded()

    KeyboardHelper.defaultHelper.addDelegate(self)

    playlistFRC?.delegate = self

    NotificationCenter.default.addObserver(
      self,
      selector: #selector(dynamicFontChanged),
      name: .dynamicFontChanged,
      object: nil
    )
  }

  override public func viewWillAppear(_ animated: Bool) {
    super.viewWillAppear(animated)
    reloadSearchEngines()
    reloadSearchData()
  }

  override public func viewWillTransition(
    to size: CGSize,
    with coordinator: UIViewControllerTransitionCoordinator
  ) {
    super.viewWillTransition(to: size, with: coordinator)
    // The height of the suggestions row may change, so call reloadData() to recalculate cell heights.
    coordinator.animate(
      alongsideTransition: { _ in
        self.collectionView.reloadData()
      },
      completion: nil
    )
  }

  private func animateSearchEnginesWithKeyboard(_ keyboardState: KeyboardState) {
    layoutQuickSearchView()

    UIViewPropertyAnimator(
      duration: keyboardState.animationDuration,
      curve: keyboardState.animationCurve
    ) {
      self.view.layoutIfNeeded()
    }
    .startAnimation()
  }

  @objc func dynamicFontChanged(_ notification: Notification) {
    if notification.name == .dynamicFontChanged {
      reloadSearchData()
    }
  }

  // MARK: Internal

  private func setupQuickSearchViewIfNeeded() {
    guard dataSource.isAIChatAvailable || dataSource.hasQuickSearchEngines
    else {
      layoutCollectionView()
      return
    }

    addChild(quickSearchHostingController)
    view.addSubview(quickSearchHostingController.view)
    view.addSubview(quickSearchSeparator)
    quickSearchHostingController.didMove(toParent: self)

    quickSearchHostingController.view.translatesAutoresizingMaskIntoConstraints = false
    quickSearchHostingController.view.backgroundColor = browserColors.chromeBackground

    layoutQuickSearchView()
    layoutCollectionView()

    quickSearchSeparator.snp.makeConstraints {
      $0.bottom.equalTo(quickSearchHostingController.view.snp.top)
      $0.leading.trailing.equalTo(view)
    }
  }

  func layoutQuickSearchView() {
    guard dataSource.isAIChatAvailable || dataSource.hasQuickSearchEngines else { return }

    let keyboardHeight =
      KeyboardHelper.defaultHelper.currentState?.intersectionHeightForView(view) ?? 0

    quickSearchHostingController.view.snp.remakeConstraints { make in
      make.leading.trailing.equalTo(view)
      if isUsingBottomBar {
        let offset: CGFloat
        if keyboardHeight > 0 {
          offset =
            keyboardHeight - abs(additionalSafeAreaInsets.bottom - view.safeAreaInsets.bottom)
        } else {
          offset = 0
        }
        make.bottom.equalTo(view.safeArea.bottom).offset(-offset)
      } else {
        var offset: CGFloat = 0
        if keyboardHeight > 0 {
          offset = keyboardHeight - view.safeAreaInsets.bottom
        }
        make.bottom.equalTo(view.safeArea.bottom).offset(-offset)
      }
    }
  }

  private func layoutCollectionView() {
    collectionView.snp.remakeConstraints { make in
      make.top.equalTo(view.snp.top)
      make.leading.trailing.equalTo(view)
      if quickSearchHostingController.view.superview == nil {
        let keyboardHeight =
          KeyboardHelper.defaultHelper.currentState?.intersectionHeightForView(view) ?? 0
        if isUsingBottomBar {
          let offset: CGFloat
          if keyboardHeight > 0 {
            offset =
              keyboardHeight - abs(additionalSafeAreaInsets.bottom - view.safeAreaInsets.bottom)
          } else {
            offset = 0
          }
          make.bottom.equalTo(view.safeArea.bottom).offset(-offset)
        } else {
          make.bottom.equalTo(view).offset(-keyboardHeight)
        }
      } else {
        make.bottom.equalTo(quickSearchHostingController.view.snp.top)
      }
    }
  }

  func reloadSearchData() {
    dataSource.querySuggestClient()
  }

  func setupSearchEngineList() {
    // Cancel requests that are not executed
    dataSource.cancelPendingSuggestionsRequests()
    // Query and reload the table with new search suggestions.
    dataSource.querySuggestClient()
    dataSource.setupSearchClient()

    // Reload the footer list of search engines.
    reloadSearchEngines()
  }

  func setSearchQuery(query: String, showSearchSuggestions: Bool = true) {
    dataSource.searchQuery = query
    // Do not query suggestions if the text entred is suspicious
    if showSearchSuggestions {
      dataSource.querySuggestClient()
    }
    // fetch media
    if let playlistFRC, !query.isEmpty {
      playlistFRC.fetchRequest.predicate = NSPredicate(format: "name CONTAINS[c] %@", query)
      try? playlistFRC.performFetch()
    }
    updateAvailableOnYourDeviceItems()
  }

  private func makeQuickSearchView() -> QuickSearchView {
    QuickSearchView(
      isAiChatAvailable: dataSource.isAIChatAvailable,
      items: dataSource.quickSearchItems,
      onSelection: { [weak self] item in
        switch item.source {
        case .aiChat:
          self?.didClickLeoButton()
        case .engine(let engine):
          self?.didSelectEngine(engine)
        case .braveVertical(let vertical):
          self?.didSelectBraveSearchVertical(vertical)
        case .searchEngine(let searchEngine):
          self?.didSelectSearchEngine(searchEngine)
        }
      },
      onOpenMore: { [weak self] in
        self?.searchDelegate?.presentQuickSearchEnginesViewController()
      }
    )
  }

  private func searchSuggestionOptin(enable: Bool) {
    dataSource.searchEngines?.shouldShowSearchSuggestions = enable
    dataSource.searchEngines?.shouldShowSearchSuggestionsOptIn = false

    if enable {
      self.dataSource.querySuggestClient()
    }

    collectionView.reloadData()
  }

  private func updateQuickSearchView() {
    let shouldShow = dataSource.isAIChatAvailable || dataSource.hasQuickSearchEngines
    let isShowing = quickSearchHostingController.parent != nil

    if shouldShow, !isShowing {
      addChild(quickSearchHostingController)
      view.addSubview(quickSearchHostingController.view)
      view.addSubview(quickSearchSeparator)
      quickSearchHostingController.didMove(toParent: self)

      quickSearchHostingController.view.translatesAutoresizingMaskIntoConstraints = false
      quickSearchHostingController.view.backgroundColor = browserColors.chromeBackground

      layoutQuickSearchView()
      quickSearchSeparator.snp.remakeConstraints {
        $0.bottom.equalTo(quickSearchHostingController.view.snp.top)
        $0.leading.trailing.equalTo(view)
      }
    } else if !shouldShow, isShowing {
      quickSearchHostingController.willMove(toParent: nil)
      quickSearchHostingController.view.removeFromSuperview()
      quickSearchHostingController.removeFromParent()
      quickSearchSeparator.removeFromSuperview()
    }

    layoutCollectionView()
  }

  func reloadSearchEngines() {
    quickSearchHostingController.rootView = makeQuickSearchView()
    updateQuickSearchView()
  }

  public func loader(dataLoaded data: [Site]) {
    allSiteData = data
    collectionView.reloadData()
  }

  private func changeBraveSearchPromotionState() {
    // The promotion state will changed "maybeLaterUpcomingSession" next launch
    if Preferences.BraveSearch.braveSearchPromotionCompletionState.value
      != BraveSearchPromotionState.maybeLaterSameSession.rawValue
    {
      Preferences.BraveSearch.braveSearchPromotionCompletionState.value += 1
    }
  }

  private func submitSeachTemplateQuery(isBraveSearchPromotion: Bool) {
    if !dataSource.isPrivate {
      RecentSearch.addItem(type: .text, text: dataSource.searchQuery, websiteUrl: nil)
    }
    searchDelegate?.searchViewController(
      self,
      didSubmit: dataSource.searchQuery,
      braveSearchPromotion: isBraveSearchPromotion
    )
  }

  private func submitSearchQueryToAIChat() {
    searchDelegate?.searchViewController(
      self,
      didSubmitAIChat: dataSource.searchQuery
    )
  }

  private func searchLayoutSection(
    headerEnabled: Bool,
    footerEnabled: Bool
  ) -> NSCollectionLayoutSection {
    let itemSize = NSCollectionLayoutSize(
      widthDimension: .fractionalWidth(1),
      heightDimension: .estimated(52)
    )
    let item = NSCollectionLayoutItem(layoutSize: itemSize)
    let groupSize = NSCollectionLayoutSize(
      widthDimension: .fractionalWidth(1),
      heightDimension: .estimated(52)
    )
    let group = NSCollectionLayoutGroup.vertical(layoutSize: groupSize, subitems: [item])
    let section = NSCollectionLayoutSection(group: group)
    section.contentInsets = .init(top: 12, leading: 8, bottom: 12, trailing: 8)

    var supplementaryItems = [NSCollectionLayoutBoundarySupplementaryItem]()
    if headerEnabled {
      let headerItemSize = NSCollectionLayoutSize(
        widthDimension: .fractionalWidth(1),
        heightDimension: .absolute(46)
      )
      let headerItem = NSCollectionLayoutBoundarySupplementaryItem(
        layoutSize: headerItemSize,
        elementKind: UICollectionView.elementKindSectionHeader,
        alignment: .top
      )
      headerItem.contentInsets = .init(top: 0, leading: 20, bottom: 0, trailing: 20)
      supplementaryItems.append(headerItem)

      let backgroundItem = NSCollectionLayoutDecorationItem.background(
        elementKind: CollectionLayoutDecorationItemElementKind.backgroundWithHeader
      )
      backgroundItem.contentInsets = .init(top: 0, leading: 8, bottom: 0, trailing: 8)
      section.decorationItems = [backgroundItem]
    } else {
      let backgroundItem = NSCollectionLayoutDecorationItem.background(
        elementKind: CollectionLayoutDecorationItemElementKind.backgroundPlain
      )
      backgroundItem.contentInsets = .init(top: 0, leading: 8, bottom: 0, trailing: 8)
      section.decorationItems = [backgroundItem]
    }

    if footerEnabled {
      if isSiteDataShowMoreAvailable {
        let footerItemSize = NSCollectionLayoutSize(
          widthDimension: .fractionalWidth(1),
          heightDimension: .estimated(30)
        )
        let footerItem = NSCollectionLayoutBoundarySupplementaryItem(
          layoutSize: footerItemSize,
          elementKind: UICollectionView.elementKindSectionFooter,
          alignment: .bottom
        )
        footerItem.contentInsets = .init(top: 0, leading: 20, bottom: 0, trailing: 20)
        supplementaryItems.append(footerItem)
      }
    }

    section.boundarySupplementaryItems = supplementaryItems

    return section
  }

  private func searchSuggestionOptinLayoutSection() -> NSCollectionLayoutSection {
    let quickBarItemSize = NSCollectionLayoutSize(
      widthDimension: .fractionalWidth(1),
      heightDimension: .estimated(52)
    )
    let quickBarItem = NSCollectionLayoutItem(layoutSize: quickBarItemSize)

    let separatorItemSize = NSCollectionLayoutSize(
      widthDimension: .fractionalWidth(1),
      heightDimension: .absolute(1)
    )
    let separatorItem = NSCollectionLayoutItem(layoutSize: separatorItemSize)
    separatorItem.contentInsets = .init(top: 0, leading: 16, bottom: 0, trailing: 16)

    let optinItemSize = NSCollectionLayoutSize(
      widthDimension: .fractionalWidth(1),
      heightDimension: .estimated(130)
    )
    let optinItem = NSCollectionLayoutItem(layoutSize: optinItemSize)

    let groupSize = NSCollectionLayoutSize(
      widthDimension: .fractionalWidth(1),
      heightDimension: .estimated(183)
    )
    let group = NSCollectionLayoutGroup.vertical(
      layoutSize: groupSize,
      subitems: [quickBarItem, separatorItem, optinItem]
    )
    group.interItemSpacing = .fixed(8)
    let section = NSCollectionLayoutSection(group: group)
    section.contentInsets = .init(top: 16, leading: 12, bottom: 8, trailing: 12)

    let backgroundItem = NSCollectionLayoutDecorationItem.background(
      elementKind: CollectionLayoutDecorationItemElementKind.backgroundPlain
    )
    backgroundItem.contentInsets = .init(top: 0, leading: 8, bottom: 0, trailing: 8)
    section.decorationItems = [backgroundItem]

    return section
  }

  private func braveSearchPromotionLayoutSection() -> NSCollectionLayoutSection {
    let itemSize = NSCollectionLayoutSize(
      widthDimension: .fractionalWidth(1),
      heightDimension: .estimated(1)
    )
    let item = NSCollectionLayoutItem(layoutSize: itemSize)
    let groupSize = NSCollectionLayoutSize(
      widthDimension: .fractionalWidth(1),
      heightDimension: .estimated(168)
    )
    let group = NSCollectionLayoutGroup.vertical(layoutSize: groupSize, subitems: [item])
    let section = NSCollectionLayoutSection(group: group)
    section.contentInsets = .init(top: 4, leading: 12, bottom: 4, trailing: 12)

    let backgroundItem = NSCollectionLayoutDecorationItem.background(
      elementKind: CollectionLayoutDecorationItemElementKind.backgroundPlain
    )
    backgroundItem.contentInsets = .init(top: 0, leading: 8, bottom: 0, trailing: 8)
    section.decorationItems = [backgroundItem]

    return section
  }

  // MARK: Actions

  private func didClickLeoButton() {
    submitSearchQueryToAIChat()
    recordQuickSearchActionP3A(option: .leo)
  }

  private var hasPendingWidgetSearchAttribution: Bool {
    searchDelegate?.searchViewControllerHasPendingWidgetSearchAttribution(self) ?? false
  }

  private func didSelectEngine(_ engine: OpenSearchEngine) {
    let localSearchQuery = dataSource.searchQuery.lowercased()
    guard
      let url = engine.searchURLForQuery(
        localSearchQuery,
        isWidgetSearchAttribution: hasPendingWidgetSearchAttribution
      )
    else {
      assertionFailure()
      return
    }

    submitQuickSearch(url: url, query: localSearchQuery, p3aOption: .searchEngine(engine))
  }

  private func didSelectSearchEngine(_ searchEngine: SearchEngine) {
    let localSearchQuery = dataSource.searchQuery.lowercased()
    guard
      let url = dataSource.searchURL(
        for: searchEngine,
        query: localSearchQuery,
        isWidgetSearchAttribution: hasPendingWidgetSearchAttribution
      )
    else {
      assertionFailure()
      return
    }

    submitQuickSearch(url: url, query: localSearchQuery, p3aOption: .searchProvider(searchEngine))
  }

  private func didSelectBraveSearchVertical(_ vertical: BraveSearchVertical) {
    let localSearchQuery = dataSource.searchQuery.lowercased()
    guard
      let url = vertical.searchURL(
        for: localSearchQuery,
        isWidgetSearchAttribution: hasPendingWidgetSearchAttribution
      )
    else {
      assertionFailure()
      return
    }

    submitQuickSearch(url: url, query: localSearchQuery, p3aOption: .braveVertical)
  }

  private func submitQuickSearch(url: URL, query: String, p3aOption: P3AQuickSearchOption) {
    if !dataSource.isPrivate {
      RecentSearch.addItem(type: .website, text: query, websiteUrl: url.absoluteString)
    }
    searchDelegate?.searchViewController(self, didSelectURL: url)
    recordQuickSearchActionP3A(option: p3aOption)
  }

  @objc func onShowMorePressed() {
    showAllSiteData = true
    collectionView.reloadData()
  }

  @objc func onBraveSearchPromotionOptinButton() {
    submitSeachTemplateQuery(isBraveSearchPromotion: true)
    collectionView.reloadData()
  }

  @objc func onBraveSearchPromtionIgnoreButton() {
    changeBraveSearchPromotionState()
    collectionView.reloadData()
  }

  @objc func onSearchSuggestionEnableButton() {
    searchSuggestionOptin(enable: true)
  }

  @objc func onSearchSuggestionDisableButton() {
    searchSuggestionOptin(enable: false)
  }
}

// MARK: - UICollectionViewDelegate, UICollectionViewDataSource
extension SearchViewController: UICollectionViewDelegate, UICollectionViewDataSource {
  public func numberOfSections(in collectionView: UICollectionView) -> Int {
    availableSections.count
  }

  public func collectionView(
    _ collectionView: UICollectionView,
    numberOfItemsInSection section: Int
  ) -> Int {
    let section = availableSections[section]

    switch section {
    case .searchSuggestionsOptIn:
      return 3  // quick bar + separator + optin
    case .searchSuggestions:
      guard
        let shouldShowSuggestions = dataSource.searchEngines?.shouldShowSearchSuggestions,
        shouldShowSuggestions
      else {
        return 1  // quick bar
      }

      let searchSuggestionsCount = min(
        dataSource.suggestions.count,
        dataSource.maxSearchSuggestions
      )

      return !dataSource.searchQuery.looksLikeAURL()
        && !dataSource.isPrivate ? searchSuggestionsCount + 1 : 1  // + 1 for quickBar
    case .openTabsAndHistoryAndBookmarks:
      return availableOnYourDeviceItems.count
    case .findInPage:
      return 1
    case .braveSearchPromotion:
      return 1
    }
  }

  public func collectionView(
    _ collectionView: UICollectionView,
    cellForItemAt indexPath: IndexPath
  ) -> UICollectionViewCell {
    let section = availableSections[indexPath.section]
    switch section {
    case .searchSuggestionsOptIn:
      if indexPath.row == 0 {
        // quick bar
        let cell = collectionView.dequeueReusableCell(for: indexPath) as SearchSuggestionCell
        cell.setTitle(String(format: Strings.searchQuickBarPrefix, dataSource.searchQuery))
        cell.isPrivateBrowsing = dataSource.isPrivate

        return cell
      } else if indexPath.row == 1 {
        let cell = collectionView.dequeueReusableCell(
          withReuseIdentifier: CollectionViewCellReuseIdentifier.searchOptinSeparatorCellIdentifier,
          for: indexPath
        )
        cell.backgroundColor = UIColor(braveSystemName: .dividerSubtle)

        return cell
      } else {
        let cell = collectionView.dequeueReusableCell(for: indexPath) as SearchActionsCell
        cell.do {
          $0.layer.cornerRadius = 12
          $0.layer.cornerCurve = .continuous
          $0.titleLabel.text = Strings.recentSearchSuggestionsTitle
          $0.subtitleLabel.text = Strings.searchSuggestionsSubtitle
          $0.imageView.image = UIImage(named: "search-suggestion-opt-in", in: .module, with: nil)
          $0.primaryButton.setTitle(
            Strings.recentSearchEnableSuggestions,
            for: .normal
          )
          $0.primaryButton.addTarget(
            self,
            action: #selector(onSearchSuggestionEnableButton),
            for: .touchUpInside
          )
          $0.secondaryButton.setTitle(
            Strings.recentSearchDisableSuggestions,
            for: .normal
          )
          $0.secondaryButton.addTarget(
            self,
            action: #selector(onSearchSuggestionDisableButton),
            for: .touchUpInside
          )
        }

        return cell
      }
    case .searchSuggestions:
      let cell = collectionView.dequeueReusableCell(for: indexPath) as SearchSuggestionCell
      if indexPath.row == 0 {
        // quick bar
        cell.setTitle(String(format: Strings.searchQuickBarPrefix, dataSource.searchQuery))
        cell.isPrivateBrowsing = dataSource.isPrivate

        return cell
      } else {  // search suggestion opt-in
        if let suggestion = dataSource.suggestions[safe: indexPath.row - 1] {
          cell.setTitle(suggestion)
          cell.openButtonActionHandler = { [weak self] in
            guard let self = self else { return }

            self.searchDelegate?.searchViewController(self, didLongPressSuggestion: suggestion)
          }
        }

        return cell
      }
    case .braveSearchPromotion:
      let cell = collectionView.dequeueReusableCell(for: indexPath) as SearchActionsCell
      cell.do {
        $0.backgroundColor = UIColor(braveSystemName: .containerInteractive)
        $0.layer.cornerRadius = 12
        $0.titleLabel.text = Strings.BraveSearchPromotion.braveSearchPromotionBannerTitle
        $0.subtitleLabel.text = Strings.BraveSearchPromotion.braveSearchPromotionBannerDescription
        $0.imageView.image = UIImage(named: "brave-search-promotion", in: .module, with: nil)
        $0.primaryButton.setTitle(
          Strings.BraveSearchPromotion.braveSearchPromotionBannerTryButtonTitle,
          for: .normal
        )
        $0.primaryButton.addTarget(
          self,
          action: #selector(onBraveSearchPromotionOptinButton),
          for: .touchUpInside
        )
        $0.secondaryButton.setTitle(
          Preferences.BraveSearch.braveSearchPromotionCompletionState.value
            != BraveSearchPromotionState.maybeLaterUpcomingSession.rawValue
            ? Strings.BraveSearchPromotion.braveSearchPromotionBannerMaybeLaterButtonTitle
            : Strings.BraveSearchPromotion.braveSearchPromotionBannerDismissButtonTitle,
          for: .normal
        )
        $0.secondaryButton.addTarget(
          self,
          action: #selector(onBraveSearchPromtionIgnoreButton),
          for: .touchUpInside
        )
      }

      return cell
    case .findInPage:
      let cell = collectionView.dequeueReusableCell(for: indexPath) as SearchFindInPageCell
      cell.setCellTitle(dataSource.searchQuery)
      cell.isPrivateBrowsing = dataSource.isPrivate
      return cell
    case .openTabsAndHistoryAndBookmarks:
      let cell = collectionView.dequeueReusableCell(for: indexPath) as SearchOnYourDeviceCell
      cell.isPrivateBrowsing = dataSource.isPrivate
      let onYourDeviceItem = availableOnYourDeviceItems[indexPath.row]
      if let site = onYourDeviceItem.site {
        cell.setSite(site)
      } else if let playlistItem = onYourDeviceItem.playlistItem {
        cell.setPlaylistItem(playlistItem)
      }

      return cell
    }
  }

  public func collectionView(
    _ collectionView: UICollectionView,
    viewForSupplementaryElementOfKind kind: String,
    at indexPath: IndexPath
  ) -> UICollectionReusableView {
    let section = availableSections[indexPath.section]

    if kind == UICollectionView.elementKindSectionHeader {
      if let header =
        collectionView
        .dequeueReusableSupplementaryView(
          ofKind: kind,
          withReuseIdentifier: SupplementaryViewReuseIdentifier.searchHeaderIdentifier,
          for: indexPath
        ) as? SearchSectionHeaderView
      {
        header.isPrivateBrowsing = dataSource.isPrivate
        switch section {
        case .searchSuggestionsOptIn, .searchSuggestions, .braveSearchPromotion:
          assertionFailure("no header for this section")
        case .findInPage:
          header.setTitle(Strings.findOnPageSectionHeader)
        case .openTabsAndHistoryAndBookmarks:
          header.setTitle(Strings.searchHistorySectionHeader)
        }
        return header
      }
    } else if kind == UICollectionView.elementKindSectionFooter {
      if let footer =
        collectionView
        .dequeueReusableSupplementaryView(
          ofKind: kind,
          withReuseIdentifier: SupplementaryViewReuseIdentifier.inYourDeviceSectionFooterIdentifer,
          for: indexPath
        ) as? TopSitesRecentSearchFooterView
      {
        footer.isPrivateBrowsing = dataSource.isPrivate

        let tapGesture = UITapGestureRecognizer(
          target: self,
          action: #selector(onShowMorePressed)
        )
        footer.addGestureRecognizer(tapGesture)
        footer.isUserInteractionEnabled = true

        return footer
      }
    }
    return
      collectionView
      .dequeueReusableSupplementaryView(
        ofKind: kind,
        withReuseIdentifier: SupplementaryViewReuseIdentifier.searchHeaderIdentifier,
        for: indexPath
      )
  }

  public func collectionView(
    _ collectionView: UICollectionView,
    didSelectItemAt indexPath: IndexPath
  ) {
    guard let section = availableSections[safe: indexPath.section] else { return }

    switch section {
    case .searchSuggestionsOptIn:
      if indexPath.row == 0 {
        // quick bar
        submitSeachTemplateQuery(isBraveSearchPromotion: false)
      }
    case .searchSuggestions:
      if indexPath.row == 0 {
        // quick bar
        submitSeachTemplateQuery(isBraveSearchPromotion: false)
      } else {
        // Assume that only the default search engine can provide search suggestions.
        let engine = dataSource.searchEngines?.defaultEngine(
          forType: dataSource.isPrivate ? .privateMode : .standard
        )
        let suggestion = dataSource.suggestions[indexPath.row - 1]

        var url = URIFixup.getURL(suggestion)
        if url == nil {
          let widgetAttr =
            searchDelegate?.searchViewControllerHasPendingWidgetSearchAttribution(self) ?? false
          url = engine?.searchURLForQuery(suggestion, isWidgetSearchAttribution: widgetAttr)
        }

        if let url = url {
          if !dataSource.isPrivate {
            RecentSearch.addItem(type: .website, text: suggestion, websiteUrl: url.absoluteString)
          }
          searchDelegate?.searchViewController(self, didSelectURL: url)
        }
      }
    case .braveSearchPromotion:
      return
    case .findInPage:
      let localSearchQuery = dataSource.searchQuery.lowercased()
      searchDelegate?.searchViewController(self, shouldFindInPage: localSearchQuery)
    case .openTabsAndHistoryAndBookmarks:
      let onYourDeviceItem = availableOnYourDeviceItems[indexPath.row]
      if let site = onYourDeviceItem.site {
        if let url = URL(string: site.url) {
          if site.siteType == .tab {
            var tabId: UUID?
            if let siteId = site.tabID {
              tabId = UUID(uuidString: siteId)
            }
            searchDelegate?.searchViewController(self, didSelectOpenTab: (tabId, url))
          } else {
            searchDelegate?.searchViewController(self, didSelectURL: url)
          }
        }
      } else if let playlistItem = onYourDeviceItem.playlistItem {
        searchDelegate?.searchViewController(self, didSelectPlaylistItem: playlistItem)
      }
    }
  }
}

// MARK: - SearchSuggestionDataSourceDelegate

extension SearchViewController: SearchSuggestionDataSourceDelegate {
  func searchSuggestionDataSourceReloaded() {
    collectionView.reloadData()
  }

  func searchSuggestionDataSourceEnginesChanged() {
    reloadSearchEngines()
  }
}

// MARK: - KeyboardHelperDelegate

extension SearchViewController: KeyboardHelperDelegate {
  public func keyboardHelper(
    _ keyboardHelper: KeyboardHelper,
    keyboardWillShowWithState state: KeyboardState
  ) {
    animateSearchEnginesWithKeyboard(state)
  }

  public func keyboardHelper(
    _ keyboardHelper: KeyboardHelper,
    keyboardWillHideWithState state: KeyboardState
  ) {
    animateSearchEnginesWithKeyboard(state)
  }
}

// MARK: - UILongPressGestureRecognizer

extension SearchViewController {
  @objc func onSuggestionLongPressed(_ gestureRecognizer: UILongPressGestureRecognizer) {
    if gestureRecognizer.state == .began {
      let location = gestureRecognizer.location(in: self.collectionView)
      if let indexPath = collectionView.indexPathForItem(at: location),
        let section = availableSections[safe: indexPath.section],
        let suggestion = dataSource.suggestions[safe: indexPath.row - 1],
        section == .searchSuggestions
      {
        searchDelegate?.searchViewController(self, didLongPressSuggestion: suggestion)
      }
    }
  }
}

// MARK: - NSFetchedResultsControllerDelegate

extension SearchViewController: NSFetchedResultsControllerDelegate {
  public func controller(
    _ controller: NSFetchedResultsController<NSFetchRequestResult>,
    didChange anObject: Any,
    at indexPath: IndexPath?,
    for type: NSFetchedResultsChangeType,
    newIndexPath: IndexPath?
  ) {
    updateAvailableOnYourDeviceItems()
  }

  public func controllerDidChangeContent(
    _ controller: NSFetchedResultsController<NSFetchRequestResult>
  ) {
    updateAvailableOnYourDeviceItems()
  }

  public func controllerWillChangeContent(
    _ controller: NSFetchedResultsController<NSFetchRequestResult>
  ) {
    updateAvailableOnYourDeviceItems()
  }
}

// MARK: - P3A

private enum QuickSearchP3AAnswer: Int, CaseIterable {
  case leo = 1
  case defaultEngine = 2
  case google = 3
  case youtube = 4
  case bing = 5
  case ecosia = 6
  case duckduckgo = 7
  case qwant = 8
  case startpage = 9
  case brave = 10
  case other = 11
}

private enum P3AQuickSearchOption {
  case leo
  case searchEngine(OpenSearchEngine)
  case searchProvider(SearchEngine)
  case braveVertical
}

extension SearchViewController {
  fileprivate func recordQuickSearchActionP3A(option: P3AQuickSearchOption) {
    let answer: QuickSearchP3AAnswer
    switch option {
    case .leo:
      answer = .leo
    case .braveVertical:
      // Verticals are Brave Search with a different path, so they count as Brave Search.
      answer = .brave
    case .searchEngine(let engine):
      if let engineID = engine.engineID, !engine.isCustomEngine {
        let isDefaultEngine =
          dataSource.searchEngines?.isEngineDefault(
            engine,
            type: dataSource.isPrivate ? .privateMode : .standard
          ) ?? false
        if isDefaultEngine {
          answer = .defaultEngine
        } else {
          switch engineID {
          case InitialSearchEngines.SearchEngineID.google.quickSearchP3AId:
            answer = .google
          case InitialSearchEngines.SearchEngineID.bing.quickSearchP3AId:
            answer = .bing
          case InitialSearchEngines.SearchEngineID.ecosia.quickSearchP3AId:
            answer = .ecosia
          case InitialSearchEngines.SearchEngineID.duckduckgo.quickSearchP3AId:
            answer = .duckduckgo
          case InitialSearchEngines.SearchEngineID.qwant.quickSearchP3AId:
            answer = .qwant
          case InitialSearchEngines.SearchEngineID.startpage.quickSearchP3AId:
            answer = .startpage
          case InitialSearchEngines.SearchEngineID.braveSearch.quickSearchP3AId:
            answer = .brave
          default:
            answer = .other
          }
        }
      } else if engine.isCustomEngine,
        engine.shortName.caseInsensitiveCompare("Youtube") == .orderedSame
      {
        answer = .youtube
      } else {
        answer = .other
      }
    case .searchProvider(let searchEngine):
      if searchEngine.id == dataSource.defaultSearchProvider?.id {
        answer = .defaultEngine
      } else {
        switch searchEngine.prepopulateID {
        case .google: answer = .google
        case .bing: answer = .bing
        case .ecosia: answer = .ecosia
        case .duckDuckGo: answer = .duckduckgo
        case .qwant: answer = .qwant
        case .startpage: answer = .startpage
        case .brave: answer = .brave
        case .youtube: answer = .youtube
        default: answer = .other
        }
      }
    }
    var storages = Dictionary(
      uniqueKeysWithValues: QuickSearchP3AAnswer.allCases.map {
        ($0, P3ATimedStorage<Int>.quickSearchMostUsedStorage(for: $0))
      }
    )
    storages[answer]?.append(value: 1)
    let maxCount = storages.values.map(\.combinedValue).max() ?? 0
    let mostUsedAnswer =
      storages[answer]?.combinedValue == maxCount
      ? answer
      : storages.max { $0.value.combinedValue < $1.value.combinedValue }?.key ?? answer
    UmaHistogramEnumeration("Brave.Search.QuickMostUsedAction", sample: mostUsedAnswer)
  }
}

extension P3ATimedStorage where Value == Int {
  fileprivate static func quickSearchMostUsedStorage(for answer: QuickSearchP3AAnswer) -> Self {
    .init(name: "quick-search-most-used-\(answer.rawValue)", lifetimeInDays: 7)
  }
}
