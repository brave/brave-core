// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShared
import BraveShields
import Foundation
import OSLog
import Preferences
import Shared
@_spi(ChromiumWebViewAccess) import Web

extension TabDataValues {
  private struct BraveSearchTabHelperKey: TabDataKey {
    static var defaultValue: BraveSearchTabHelper?
  }
  var braveSearch: BraveSearchTabHelper? {
    get { self[BraveSearchTabHelperKey.self] }
    set { self[BraveSearchTabHelperKey.self] = newValue }
  }
}

class BraveSearchTabHelper: TabObserver, TabPolicyDecider, BraveSearchMakeDefaultTabHelperBridge {
  private weak var tab: (any TabState)?
  private let rewards: BraveRewards
  private let searchEngines: SearchEngines

  /// A helper property that handles native to Brave Search communication.
  private var braveSearchManager: BraveSearchManager?

  /// A helper property that handles Brave Search Result Ads.
  private(set) var braveSearchResultAdManager: BraveSearchResultAdManager?

  var presentSearchResultClickedInfoBar: (() -> Void)?

  var presentInQuickView: ((URL, any TabState) -> Void)?

  /// A link click on Brave Search's `/ask` page that `HttpsUpgradeTabHelper` upgraded to
  /// `https` before we could route it into QuickView. We let it load for real in this tab
  /// and only open QuickView once `tabDidFinishNavigation` confirms it actually landed on
  /// the upgraded page rather than a failure/interstitial.
  private var pendingQuickViewUpgradeURL: URL?

  init(tab: some TabState, rewards: BraveRewards, searchEngines: SearchEngines) {
    self.tab = tab
    self.rewards = rewards
    self.searchEngines = searchEngines

    tab.addObserver(self)
    tab.addPolicyDecider(self)
  }

  deinit {
    tab?.removeObserver(self)
    tab?.removePolicyDecider(self)
  }

  // MARK: - Brave Search Default Prompts

  /// Tracks how many in current browsing session the user has been prompted to set Brave Search as a default
  /// while on one of Brave Search websites.
  private static var canSetAsDefaultCounter = 0
  /// How many times user should be shown the default browser prompt on Brave Search websites.
  private static let maxCountOfDefaultBrowserPromptsPerSession = 3
  /// How many times user is shown the default browser prompt in total, this does not reset between app launches.
  private static let maxCountOfDefaultBrowserPromptsTotal = 10

  func checkCanSetBraveSearchAsDefault() -> Bool {
    guard let tab else { return false }
    if tab.isPrivate {
      Logger.module.debug("Private mode detected, skipping setting Brave Search as a default")
      return false
    }

    let maximumPromptCount = Preferences.Search.braveSearchDefaultBrowserPromptCount
    if Self.canSetAsDefaultCounter >= Self.maxCountOfDefaultBrowserPromptsPerSession
      || maximumPromptCount.value >= Self.maxCountOfDefaultBrowserPromptsTotal
    {
      Logger.module.debug("Maximum number of tries of Brave Search website prompts reached")
      return false
    }

    Self.canSetAsDefaultCounter += 1
    maximumPromptCount.value += 1

    let defaultEngine = searchEngines.defaultEngine(forType: .standard)?.shortName
    return defaultEngine != OpenSearchEngine.EngineNames.brave
  }

  func setBraveSearchAsDefault() {
    searchEngines.updateDefaultEngine(
      OpenSearchEngine.EngineNames.brave,
      forType: .standard
    )
  }

  // MARK: - BraveSearchMakeDefaultTabHelperBridge

  func getCanSetDefaultSearchProvider() -> Bool {
    checkCanSetBraveSearchAsDefault()
  }

  func setIsDefaultSearchProvider() {
    setBraveSearchAsDefault()
  }

  // MARK: - TabObserver

  func tabDidCreateWebView(_ tab: some TabState) {
    if FeatureList.kUseProfileWebViewConfiguration.enabled {
      BraveWebView.from(tab: tab)?.braveSearchHelper = self
    }
  }

  func tabDidFinishNavigation(_ tab: some TabState) {
    if FeatureList.kUseProfileWebViewConfiguration.enabled,
      let webView = BraveWebView.from(tab: tab),
      let url = tab.lastCommittedURL,
      DomainUserScript(for: url, isPrivateBrowsing: tab.isPrivate) == .braveSearchHelper
    {
      webView.fetchSearchAdCreatives { [weak self] creativesJSON in
        guard let self, let creativesJSON else { return }
        do {
          let data = Data(creativesJSON.utf8)
          let creatives = try JSONDecoder().decode(
            [SearchResultAdResponse.SearchResultAd].self,
            from: data
          )
          let response = SearchResultAdResponse(creatives: creatives)
          processSearchResultAds(response)
        } catch {
          Logger.module.error("Failed to parse search result ads response")
        }
      }
    }
    // Second attempt to inject results to the BraveSearch.
    // This will be called if we got fallback results faster than
    // the page navigation.
    if let braveSearchManager = braveSearchManager {
      // Fallback results are ready before navigation finished,
      // they must be injected here.
      if !braveSearchManager.fallbackQueryResultsPending {
        injectResults(into: tab)
      }
    } else {
      // If not applicable, null results must be injected regardless.
      // The website waits on us until this is called with either results or null.
      injectResults(into: tab)
    }

    resolvePendingQuickViewUpgrade(tab: tab)
  }

  func tabWillBeDestroyed(_ tab: some TabState) {
    pendingQuickViewUpgradeURL = nil
    tab.removeObserver(self)
    tab.removePolicyDecider(self)
  }

  /// Checks whether a navigation we deferred a QuickView decision on (see
  /// `shouldAllowRequest`) actually landed on the expected upgraded page, and if so, opens
  /// QuickView now. Otherwise leaves the tab exactly as `HttpsUpgradeTabHelper` left it
  private func resolvePendingQuickViewUpgrade(tab: some TabState) {
    guard let pendingUpgradeURL = pendingQuickViewUpgradeURL else { return }
    pendingQuickViewUpgradeURL = nil
    guard let committedURL = tab.lastCommittedURL,
      committedURL.baseDomain == pendingUpgradeURL.baseDomain,
      InternalURL(committedURL) == nil
    else {
      return
    }
    // The upgrade succeeded, but it actually navigated this (real, visible) tab away from
    // `/ask` to get there. Restore `/ask` before handing off to QuickView, which does its
    // own fresh load of the same (now known-good) URL in a separate, throwaway tab.
    if tab.backForwardList?.backList.isEmpty == false {
      tab.goBack()
    }
    // Use the URL that actually finished loading, not the originally-expected `https` one:
    // standard mode's silent fallback lands on plain `http` (already allow-listed by
    // `HttpsUpgradeTabHelper` at this point), and re-requesting `https` here would just
    // repeat the same failure inside QuickView's own tab instead of showing the working page.
    presentInQuickView?(committedURL, tab)
  }

  // MARK: - TabPolicyDecider

  @MainActor
  func tab(
    _ tab: some TabState,
    shouldAllowRequest request: URLRequest,
    requestInfo: WebRequestInfo
  ) async -> WebPolicyDecision {
    guard let requestURL = request.url else { return .allow }
    if requestInfo.isMainFrame,
      BraveSearchManager.isValidURL(requestURL)
    {
      // We fetch cookies to determine if backup search was enabled on the website.
      let cookies = await tab.configuration?.websiteDataStore.httpCookieStore.allCookies() ?? []
      braveSearchManager = BraveSearchManager(
        url: requestURL,
        cookies: cookies
      )

      let isAdBlockModeAggressive =
        tab.braveShieldsHelper?.shieldLevel(
          for: requestURL,
          considerAllShieldsOption: true
        ).isAggressive ?? true

      if BraveSearchResultAdManager.shouldTriggerSearchResultAdClickedEvent(
        requestURL,
        isPrivateBrowsing: tab.isPrivate,
        isAggressiveAdsBlocking: isAdBlockModeAggressive
      ) {
        let showSearchResultAdClickedPrivacyNotice =
          rewards.ads.shouldShowSearchResultAdClickedInfoBar()
        BraveSearchResultAdManager.maybeTriggerSearchResultAdClickedEvent(
          requestURL,
          rewards: rewards,
          completion: { [weak self] success in
            guard let self, success, showSearchResultAdClickedPrivacyNotice else {
              return
            }
            presentSearchResultClickedInfoBar?()
          }
        )
      } else {
        braveSearchResultAdManager = BraveSearchResultAdManager(
          url: requestURL,
          rewards: rewards,
          isPrivateBrowsing: tab.isPrivate,
          isAggressiveAdsBlocking: isAdBlockModeAggressive
        )
      }

      if let braveSearchManager = braveSearchManager {
        braveSearchManager.fallbackQueryResultsPending = true
        braveSearchManager.shouldUseFallback { [weak self] backupQuery in
          guard let query = backupQuery else {
            braveSearchManager.fallbackQueryResultsPending = false
            return
          }

          if query.found {
            braveSearchManager.fallbackQueryResultsPending = false
          } else {
            braveSearchManager.backupSearch(with: query) { completion in
              guard let self, let tab = self.tab else { return }
              braveSearchManager.fallbackQueryResultsPending = false
              self.injectResults(into: tab)
            }
          }
        }
      }
    } else {
      braveSearchManager = nil
      braveSearchResultAdManager = nil
    }

    guard FeatureList.kQuickViewEnabled.enabled, Preferences.General.openLinkInQuickViewMode.value
    else {
      return .allow
    }

    if await shouldOpenInQuickView(
      requestURL: requestURL,
      isMainFrame: requestInfo.isMainFrame,
      navigationType: requestInfo.navigationType,
      isUserInitiated: requestInfo.isUserInitiated,
      tab: tab
    ) {
      presentInQuickView?(requestURL, tab)
      return .cancel
    }

    // `HttpsUpgradeTabHelper` runs before us and may have already cancelled the original
    // click and reissued it as this `https` request, so `requestInfo` here just describes a
    // programmatic reload, not the real click. Recover the real click's info from the
    // upgrade it's continuing, and if it would have qualified for QuickView, let the
    // navigation actually load (`HttpsUpgradeTabHelper` owns its outcome from here) and
    // decide whether to open QuickView once it finishes — see `resolvePendingQuickViewUpgrade`.
    if let pending = tab.httpsUpgradeHelper?.pendingUpgrade,
      pending.upgradedURL == requestURL,
      await shouldOpenInQuickView(
        requestURL: requestURL,
        isMainFrame: requestInfo.isMainFrame,
        navigationType: pending.originalRequestInfo.navigationType,
        isUserInitiated: pending.originalRequestInfo.isUserInitiated,
        tab: tab
      )
    {
      pendingQuickViewUpgradeURL = requestURL
    }

    return .allow
  }

  func processSearchResultAds(
    _ searchResultAds: SearchResultAdResponse
  ) {
    guard let braveSearchResultAdManager else { return }
    for ad in searchResultAds.creatives {
      guard let rewardsValue = Double(ad.rewardsValue)
      else {
        Logger.module.error("Failed to process search result ads JSON-LD")
        return
      }

      var conversion: BraveAds.CampaignConversionInfo?
      if let conversionUrlPatternValue = ad.conversionUrlPatternValue,
        let conversionObservationWindowValue = ad.conversionObservationWindowValue
      {
        let timeInterval = TimeInterval(conversionObservationWindowValue) * 1.days
        conversion = .init(
          checkoutUrlPattern: nil,
          thankYouUrlPattern: conversionUrlPatternValue,
          shouldExtractId: false,
          shouldExtractValue: false,
          observationWindow: Date(timeIntervalSince1970: timeInterval)
        )
      }

      let searchResultAd: BraveAds.CreativeSearchResultAdInfo = .init(
        type: .searchResultAd,
        placementId: ad.placementId,
        creativeInstanceId: ad.creativeInstanceId,
        creativeSetId: ad.creativeSetId,
        campaignId: ad.campaignId,
        advertiserId: ad.advertiserId,
        targetUrl: ad.landingPage,
        headlineText: ad.headlineText,
        description: ad.description,
        value: rewardsValue,
        campaignConversion: conversion
      )

      braveSearchResultAdManager.triggerSearchResultAdViewedEvent(
        placementId: ad.placementId,
        searchResultAd: searchResultAd
      )
    }
  }

  /// Call the api on the Brave Search website and passes the fallback results to it.
  /// Important: This method is also called when there is no fallback results
  /// or when the fallback call should not happen at all.
  /// The website expects the iOS device to always call this method(blocks on it).
  private func injectResults(into tab: some TabState) {
    DispatchQueue.main.async {
      // If the backup search results happen before the Brave Search loads
      // The method we pass data to is undefined.
      // For such case we do not call that method or remove the search backup manager.
      tab.evaluateJavaScript(
        functionName: "window.onFetchedBackupResults === undefined",
        contentWorld: BraveSearchScriptHandler.scriptSandbox,
        asFunction: false
      ) { (result, error) in

        if let error = error {
          Logger.module.error(
            "onFetchedBackupResults existence check error: \(error.localizedDescription, privacy: .public)"
          )
        }

        guard let methodUndefined = result as? Bool else {
          Logger.module.error(
            "onFetchedBackupResults existence check, failed to unwrap bool result value"
          )
          return
        }

        if methodUndefined {
          Logger.module.info("Search Backup results are ready but the page has not been loaded yet")
          return
        }

        var queryResult = "null"

        if let url = tab.lastCommittedURL,
          BraveSearchManager.isValidURL(url),
          let result = self.braveSearchManager?.fallbackQueryResult
        {
          queryResult = result
        }

        tab.evaluateJavaScript(
          functionName: "window.onFetchedBackupResults",
          args: [queryResult],
          contentWorld: BraveSearchScriptHandler.scriptSandbox,
          escapeArgs: false
        )

        // Cleanup
        self.braveSearchManager = nil
      }
    }
  }

  @MainActor
  private func shouldOpenInQuickView(
    requestURL: URL,
    isMainFrame: Bool,
    navigationType: WebNavigationType,
    isUserInitiated: Bool,
    tab: some TabState
  ) async -> Bool {
    guard isMainFrame,
      navigationType == .linkActivated,
      isUserInitiated,
      let sourceURL = tab.lastCommittedURL,
      BraveSearchManager.isValidURL(sourceURL),  // sourceURL needs to be valid brave search url
      sourceURL.path == "/ask",
      !BraveSearchManager.isValidURL(requestURL),  // don't intercept same-domain nav
      requestURL.isWebPage(includeDataURIs: false)
    else { return false }

    return await !BlockedDomainTabHelper.isDomainBlocked(requestURL, tab: tab)
  }
}

struct SearchResultAdResponse: Decodable {
  struct SearchResultAd: Decodable {
    let creativeInstanceId: String
    let placementId: String
    let creativeSetId: String
    let campaignId: String
    let advertiserId: String
    let landingPage: URL
    let headlineText: String
    let description: String
    let rewardsValue: String
    let conversionUrlPatternValue: String?
    let conversionAdvertiserPublicKeyValue: String?
    let conversionObservationWindowValue: Int?
  }

  let creatives: [SearchResultAd]
}
