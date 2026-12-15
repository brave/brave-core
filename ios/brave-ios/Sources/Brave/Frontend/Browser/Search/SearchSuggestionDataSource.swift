// Copyright 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import AIChat
import BraveCore
import BraveUI
import Foundation
import Preferences
import Shared
import Web
import os.log

// MARK: - SearchSuggestionDataSourceDelegate

protocol SearchSuggestionDataSourceDelegate: AnyObject {
  func searchSuggestionDataSourceReloaded()
  func searchSuggestionDataSourceEnginesChanged()
}

class SearchSuggestionDataSource {

  // MARK: SearchListSection

  enum SearchListSection: Int, CaseIterable {
    case searchSuggestionsOptIn
    case searchSuggestions
    case braveSearchPromotion
    case findInPage
    case openTabsAndHistoryAndBookmarks
  }

  let isPrivate: Bool
  let isAIChatAvailable: Bool
  let isPlaylistAvailable: Bool
  let maxSearchSuggestions = 5
  var suggestions = [String]()
  private let maxPeriodBraveSearchPromotion = 15
  private var suggestClient: SearchSuggestClient?

  weak var delegate: SearchSuggestionDataSourceDelegate?

  var searchQuery: String = "" {
    didSet {
      // Reload the tableView to show the updated text in each engine.
      delegate?.searchSuggestionDataSourceReloaded()
    }
  }

  let searchEngines: SearchEngines?
  /// The `TemplateURLService` engines, snapshotted for display
  private(set) var searchProviders: [SearchEngine] = []

  var defaultSearchProvider: SearchEngine? {
    let defaultProvider =
      isPrivate
      ? templateURLService?.defaultPrivateSearchProvider : templateURLService?.defaultSearchProvider
    guard let defaultID = defaultProvider?.syncGUID else { return nil }
    return searchProviders.first { $0.id == defaultID }
  }

  private var templateURLService: (any TemplateURLService)?
  private var observation: (any TemplateURLServiceScopedObservation)?

  private var defaultEngine: OpenSearchEngine? {
    searchEngines?.defaultEngine(forType: isPrivate ? .privateMode : .standard)
  }

  /// The default engine is pinned first — it is in the row regardless of the disabled list —
  /// followed by the remaining enabled engines. Leo is prepended separately by the view.
  var quickSearchItems: [QuickSearchItem] {
    let others: [QuickSearchItem]
    let defaultItem: QuickSearchItem
    if FeatureList.kUseChromiumSearchEngines.enabled {
      guard let defaultSearchProvider else { return [] }
      others = QuickSearchItem.quickSearchCatalog(
        from: searchProviders,
        excludingDefault: defaultSearchProvider
      )
      defaultItem = QuickSearchItem(source: .searchEngine(defaultSearchProvider))
    } else {
      guard let searchEngines, let defaultEngine else { return [] }
      others = QuickSearchItem.quickSearchCatalog(
        from: searchEngines.orderedEngines,
        excludingDefault: defaultEngine
      )
      defaultItem = QuickSearchItem(source: .engine(defaultEngine))
    }
    return (defaultItem.id.isQuickSearchEnabled ? [defaultItem] : [])
      + others.filteringQuickSearchDisabled()
  }

  /// The default engine's item, which `quickSearchItems` pins to the front of the row.
  private var defaultQuickSearchItemID: QuickSearchItemID? {
    if FeatureList.kUseChromiumSearchEngines.enabled {
      return defaultSearchProvider.map(QuickSearchItemID.init(searchEngine:))
    }
    return defaultEngine.map(QuickSearchItemID.init(engine:))
  }

  // If the user only has a single quick search engine, it is also their default one.
  // In that case, we count it as if there are no quick suggestions to show
  // Unless Default Search Engine is different than Quick Search Engine
  var hasQuickSearchEngines: Bool {
    let items = quickSearchItems
    if items.count == 1 {
      return items.first?.id != defaultQuickSearchItemID
    }
    return items.count > 1
  }

  var braveSearchPromotionAvailable: Bool {
    guard Preferences.Review.launchCount.value > 1,
      defaultEngine?.shortName != OpenSearchEngine.EngineNames.brave,
      let braveSearchPromotionLaunchDate = Preferences.BraveSearch.braveSearchPromotionLaunchDate
        .value,
      Preferences.BraveSearch.braveSearchPromotionCompletionState.value
        != BraveSearchPromotionState.dismissed.rawValue,
      Preferences.BraveSearch.braveSearchPromotionCompletionState.value
        != BraveSearchPromotionState.maybeLaterSameSession.rawValue
    else {
      return false
    }

    if let region = Locale.current.region?.identifier, region == "JP" {
      return false
    }

    let rightNow = Date()
    let nextShowDate = braveSearchPromotionLaunchDate.addingTimeInterval(
      AppConstants.isOfficialBuild
        ? maxPeriodBraveSearchPromotion.days : maxPeriodBraveSearchPromotion.minutes
    )

    if rightNow > nextShowDate {
      return false
    }

    return true
  }

  // MARK: - Initialization

  init(
    isPrivate: Bool,
    isAIChatAvailable: Bool,
    isPlaylistAvailable: Bool,
    searchEngines: SearchEngines?,
    templateURLService: (any TemplateURLService)?
  ) {
    self.isPrivate = isPrivate
    self.isAIChatAvailable = isAIChatAvailable
    self.isPlaylistAvailable = isPlaylistAvailable
    self.searchEngines = searchEngines
    self.templateURLService = templateURLService

    if FeatureList.kUseChromiumSearchEngines.enabled {
      self.observation = templateURLService?.addObserver(self)
      templateURLService?.load()
      updateSearchProviders()
    }
  }

  func querySuggestClient() {
    // Do not query suggestions if user is not opt_ed in
    if !Preferences.Search.showSuggestions.value {
      Logger.module.info("Suggestions are not enabled")
      return
    }

    cancelPendingSuggestionsRequests()

    let localSearchQuery = searchQuery.lowercased()
    if localSearchQuery.isEmpty || searchEngines?.shouldShowSearchSuggestionsOptIn == true
      || localSearchQuery.looksLikeAURL()
    {
      suggestions = []
      delegate?.searchSuggestionDataSourceReloaded()

      return
    }

    suggestClient?.query(
      localSearchQuery,
      callback: { [weak self] suggestions, error in
        guard let self = self else { return }

        self.delegate?.searchSuggestionDataSourceReloaded()
        if let error = error {
          let isSuggestClientError = error.domain == SearchSuggestClient.errorDomain

          switch error.code {
          case NSURLErrorCancelled where error.domain == NSURLErrorDomain:
            // Request was cancelled. Do nothing.
            break
          case SearchSuggestClient.invalidEngineErrorCode where isSuggestClientError:
            // Engine does not support search suggestions. Do nothing.
            break
          case SearchSuggestClient.invalidResponseErrorCode where isSuggestClientError:
            Logger.module.error("Error: Invalid search suggestion data")
          default:
            Logger.module.error("Error: \(error.description)")
          }
        } else if let suggestionList = suggestions {
          self.suggestions = suggestionList
        }

        // If there are no suggestions, just use whatever the user typed.
        if suggestions?.isEmpty ?? true {
          self.suggestions = [localSearchQuery]
        }

        // Reload the tableView to show the new list of search suggestions.
        self.delegate?.searchSuggestionDataSourceReloaded()
      }
    )
  }

  func cancelPendingSuggestionsRequests() {
    suggestClient?.cancelPendingRequest()
  }

  func setupSearchClient() {
    // Show the default search engine first.
    if !isPrivate,
      let userAgent = SearchViewController.userAgent,
      let engines = searchEngines?.defaultEngine(forType: .standard)
    {
      suggestClient = SearchSuggestClient(searchEngine: engines, userAgent: userAgent)
    }
  }

  private func updateSearchProviders() {
    searchProviders = templateURLService?.searchEngines ?? []
  }

  /// The search results page URL for `searchEngine`, resolved against the live `TemplateURL` since
  /// `SearchEngine` is only a snapshot.
  func searchURL(
    for searchEngine: SearchEngine,
    query: String,
    isWidgetSearchAttribution: Bool
  ) -> URL? {
    guard let templateURLService,
      let templateURL = templateURLService.templateURL(forGUID: searchEngine.id),
      let url = templateURL.urlRef.replaceSearchTerms(
        .init(searchTerms: query),
        searchTermsData: templateURLService.searchTermsData
      )
    else { return nil }

    return isWidgetSearchAttribution
      ? OpenSearchEngine.applyWidgetSearchAttribution(to: url) : url
  }
}

extension SearchSuggestionDataSource: TemplateURLServiceObserver {
  func templateURLServiceChanged() {
    updateSearchProviders()
    delegate?.searchSuggestionDataSourceEnginesChanged()
  }
}

// MARK: - String Extension

extension String {
  func looksLikeAURL() -> Bool {
    // The assumption here is that if the user is typing in a forward slash and there are no spaces
    // involved, it's going to be a URL. If we type a space, any url would be invalid.
    // See https://bugzilla.mozilla.org/show_bug.cgi?id=1192155 for additional details.
    return self.contains("/") && !self.contains(" ")
  }
}
