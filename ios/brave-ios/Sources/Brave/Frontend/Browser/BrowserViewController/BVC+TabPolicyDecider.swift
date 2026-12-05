// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShields
import BraveUI
import Data
import Foundation
import Growth
import MarketplaceKit
import OSLog
import Preferences
import Shared
import UIKit
import UserAgent
import Web

extension BrowserViewController: TabPolicyDecider {
  @MainActor
  public func tab(
    _ tab: some TabState,
    shouldAllowResponse response: URLResponse,
    responseInfo: WebResponseInfo
  ) async -> WebPolicyDecision {
    tab.receiveOnionLocationResponse(response, isMainFrame: responseInfo.isForMainFrame)
    let responseURL = response.url

    // Store the response in the tab
    if let responseURL = responseURL {
      tab.responses?[responseURL] = response
    }

    // Check if we upgraded to https and if so we need to update the url of frame evaluations
    if let responseURL = responseURL,
      let pageData = tab.currentPageData,
      tab.currentPageData?.upgradeFrameURL(
        forResponseURL: responseURL,
        isForMainFrame: responseInfo.isForMainFrame
      ) == true
    {
      let scriptTypes =
        await tab.currentPageData?.makeUserScriptTypes(
          isPrivateBrowsing: tab.isPrivate,
          isDeAmpEnabled: tab.profile.prefs.boolean(forPath: kDeAmpEnabled),
          isAdBlockEnabled: tab.braveShieldsHelper?.shieldLevel(
            for: pageData.mainFrameURL,
            considerAllShieldsOption: true
          ).isEnabled ?? true,
          isBlockFingerprintingEnabled: tab.braveShieldsHelper?.isShieldExpected(
            for: pageData.mainFrameURL,
            shield: .fpProtection,
            considerAllShieldsOption: true
          ) ?? true,
          isGPCEnabled: profileController.profile.prefs.boolean(
            forPath: kGlobalPrivacyControlEnabled
          )
        ) ?? []
      tab.browserData?.setCustomUserScript(scripts: scriptTypes)
    }

    return .allow
  }

  @MainActor
  public func tab(
    _ tab: some TabState,
    shouldAllowRequest request: URLRequest,
    requestInfo: WebRequestInfo
  ) async -> WebPolicyDecision {
    guard let requestURL = request.url else {
      return .cancel
    }
    if !tab.isTor {
      if Preferences.Privacy.onlyOnionInTor.value,
        requestURL.host?.lowercased().hasSuffix(".onion") == true { return .cancel }
      do { try await TorOnionPolicy.install(on: tab) }
      catch { return .cancel }
    }
    let isPrivateBrowsing = privateBrowsingManager.isPrivateBrowsing

    // Handle internal:// urls
    if InternalURL.isValid(url: requestURL) {
      // Internal pages must only ever load as main-frame documents. WKWebView does not enforce
      // frame-ancestors/X-Frame-Options for custom scheme handlers, so subframe loads must be
      // blocked here.
      guard requestInfo.isMainFrame else {
        Logger.module.error("Denying non-main-frame navigation to internal URL: \(request)")
        return .cancel
      }

      // Requests for Internal pages have a 60s timeout by default
      let isPrivilegedRequest =
        Int64(request.timeoutInterval) < Int64(Int32.max) || request.isPrivileged

      if !isPrivilegedRequest {
        Logger.module.error("Denying Unprivileged Request: \(request)")
      }
      return .allow
    }

    if requestURL.scheme == "about" {
      return .allow
    }

    if requestURL.isBookmarklet {
      return .cancel
    }

    // Universal links do not work if the request originates from the app, manual handling is required.
    if let mainDocURL = request.mainDocumentURL,
      let universalLink = UniversalLinkManager.universalLinkType(for: mainDocURL, checkPath: true),
      universalLink == .buyVPN
    {
      presentCorrespondingVPNViewController()
      return .cancel
    }

    if #available(iOS 17.4, *), !ProcessInfo.processInfo.isiOSAppOnVisionOS {
      // Accessing `MarketplaceKitURIScheme` on Vision OS results in a crash
      if requestURL.scheme == MarketplaceKitURIScheme {
        if let queryItems = URLComponents(url: requestURL, resolvingAgainstBaseURL: false)?
          .queryItems,
          let adpURL = queryItems.first(where: {
            $0.name.caseInsensitiveCompare("alternativeDistributionPackage") == .orderedSame
          })?.value?.asURL,
          requestInfo.isMainFrame,
          adpURL.baseDomain == request.url?.baseDomain
        {
          return .allow
        }
        return .cancel
      }
    }

    // handles Decentralized DNS
    if let decentralizedDNSHelper = self.decentralizedDNSHelperFor(url: requestURL),
      requestInfo.isMainFrame
    {
      let result = await decentralizedDNSHelper.lookup(
        domain: requestURL.schemelessAbsoluteDisplayString
      )
      guard !Task.isCancelled else {  // user pressed stop, or typed new url
        return .cancel
      }
      switch result {
      case .loadInterstitial(let service):
        showWeb3ServiceInterstitialPage(service: service, originalURL: requestURL)
        return .cancel
      case .load(let resolvedURL):
        if resolvedURL.isIPFSScheme,
          IpfsAPI.resolveGatewayUrl(for: resolvedURL) != nil
        {
          // FIXME: This should cancel & load the resolved IPFS URL
        } else {
          // FIXME: This should cancel & load the resolvedURL
        }
      case .none:
        break
      }
    }

    tab.currentRequestURL = requestURL

    // Website redirection logic
    if requestURL.isWebPage(includeDataURIs: false),
      requestInfo.isMainFrame,
      let redirectURL = WebsiteRedirects.redirect(for: requestURL)
    {

      tab.loadRequest(URLRequest(url: redirectURL))
      return .cancel
    }

    // Shields

    // before loading any ad-block scripts
    // await the preparation of the ad-block services
    await LaunchHelper.shared.prepareAdBlockServices(
      adBlockService: self.braveCore.adblockService
    )

    if let mainDocumentURL = request.mainDocumentURL {
      if mainDocumentURL != tab.currentPageData?.mainFrameURL {
        // Clear the current page data if the page changes.
        // Do this before anything else so that we have a clean slate.
        tab.currentPageData = PageData(mainFrameURL: mainDocumentURL)
      }

      // Handle the "forget me" feature on navigation
      if requestInfo.isMainFrame {
        // Cancel any forget data requests
        tabManager.cancelForgetData(for: mainDocumentURL, in: tab)

        // Forget any websites that have Auto Shred set to Site Tabs Closed
        // if we navigated away from the previous domain
        if let currentURL = tab.lastCommittedURL,
          !InternalURL.isValid(url: currentURL),
          let currentETLDP1 = currentURL.baseDomain,
          mainDocumentURL.baseDomain != currentETLDP1
        {
          tabManager.forgetDataIfNeeded(for: currentURL, in: tab)
        }
      }

      let isAdBlockEnabled =
        tab.braveShieldsHelper?.shieldLevel(
          for: mainDocumentURL,
          considerAllShieldsOption: true
        ).isEnabled ?? true
      let isBlockFingerprintingEnabled =
        tab.braveShieldsHelper?.isShieldExpected(
          for: mainDocumentURL,
          shield: .fpProtection,
          considerAllShieldsOption: true
        ) ?? true

      // On iOS 27+ Chromium tabs use `tab(_:alternateRequestFor:)`, while Tor tabs
      // use WKWebView directly and still apply debouncing/stripping here.
      var shouldResetInternalRedirect = false
      let modifiedRequest: URLRequest?
      if #unavailable(iOS 27) {
        shouldResetInternalRedirect = true
        modifiedRequest = getInternalRedirect(
          from: request,
          isMainFrame: requestInfo.isMainFrame,
          in: tab,
          isAdBlockEnabled: isAdBlockEnabled
        )
      } else if tab.isTor {
        shouldResetInternalRedirect = true
        modifiedRequest = requestInfo.isMainFrame
          ? debouncedOrStrippedRequest(
              from: request,
              in: tab,
              isAdBlockEnabled: isAdBlockEnabled
            )
          : nil
      } else {
        modifiedRequest = nil
      }

      if let modifiedRequest {
        tab.isInternalRedirect = true
        tab.loadRequest(modifiedRequest)

        if let url = modifiedRequest.url {
          Logger.module.debug(
            "Redirected to `\(url.absoluteString, privacy: .private)`"
          )
        }

        return .cancel
      } else if shouldResetInternalRedirect {
        tab.isInternalRedirect = false
      }

      // Set some additional user scripts
      if requestInfo.isMainFrame {
        tab.browserData?.setScripts(scripts: [
          // Add de-amp script
          // The user script manager will take care to not reload scripts if this value doesn't change
          .deAmp: tab.profile.prefs.boolean(forPath: kDeAmpEnabled),

          // Add request blocking script
          // This script will block certian `xhr` and `window.fetch()` requests
          .requestBlocking: requestURL.isWebPage(includeDataURIs: false)
            && isAdBlockEnabled,

          // The tracker protection script
          // This script will track what is blocked and increase stats
          .trackerProtectionStats: requestURL.isWebPage(includeDataURIs: false)
            && isAdBlockEnabled,

          // Add Brave search result ads processing script
          // This script will process search result ads on the Brave search page.
          .searchResultAd: BraveSearchManager.isValidURL(requestURL) && !isPrivateBrowsing,
        ])
      }

      if !requestInfo.isNewWindow {
        // Check if custom user scripts must be added to or removed from the web view.
        tab.currentPageData?.addSubframeURL(
          forRequestURL: requestURL,
          isForMainFrame: requestInfo.isMainFrame
        )
        let scriptTypes =
          await tab.currentPageData?.makeUserScriptTypes(
            isPrivateBrowsing: tab.isPrivate,
            isDeAmpEnabled: tab.profile.prefs.boolean(forPath: kDeAmpEnabled),
            isAdBlockEnabled: isAdBlockEnabled,
            isBlockFingerprintingEnabled: isBlockFingerprintingEnabled,
            isGPCEnabled: profileController.profile.prefs.boolean(
              forPath: kGlobalPrivacyControlEnabled
            )
          ) ?? []
        tab.browserData?.setCustomUserScript(scripts: scriptTypes)
      }
    }

    // This is the normal case, opening a http or https url, which we handle by loading them in this WKWebView. We
    // always allow this. Additionally, data URIs are also handled just like normal web pages
    if ["http", "https", "data", "blob", "file"].contains(requestURL.scheme) {
      // Cookie Blocking code below
      tab.browserData?.setScript(
        script: .cookieBlocking,
        enabled: tab.profile.prefs.boolean(forPath: kBlockAllCookiesEnabled)
      )

      // Reset the block alert bool on new host.
      if let newHost: String = requestURL.host, let oldHost: String = tab.visibleURL?.host,
        newHost != oldHost
      {
        self.tabManager.selectedTab?.alertShownCount = 0
        self.tabManager.selectedTab?.blockAllAlerts = false
      }

      return .allow
    }

    if requestURL.scheme?.contains("brave") == true || requestURL.scheme?.contains("chrome") == true
    {
      // brave://account should not be treated as a regular WebUI page.
      // It is part of the Settings UI and is intended to be opened only
      // from within Settings – much like you cannot open a new tab
      // and directly navigate to a settings screen (e.g. for Page Zoom).
      return requestURL.host == "account" ? .cancel : .allow
    }

    return .allow
  }
}

extension BrowserViewController {
  /// Get a possible redirect request from debouncing or query param stripping
  @available(
    iOS,
    obsoleted: 27.0,
    message: "On iOS 27+ this is applied in place via `tab(_:alternateRequestFor:request:)`"
  )
  func getInternalRedirect(
    from request: URLRequest,
    isMainFrame: Bool,
    in tab: some TabState,
    isAdBlockEnabled: Bool
  ) -> URLRequest? {
    // Only redirect for main frames
    guard let requestURL = request.url, isMainFrame else { return nil }

    // WebKit bug resolved on iOS 27+
    // https://bugs.webkit.org/show_bug.cgi?id=313542
    if #unavailable(iOS 27.0),
      FeatureList.kShouldCancelRequestsForUserAgentChange.enabled,
      let headerUserAgent = request.allHTTPHeaderFields?["User-Agent"],
      case let userAgentForType = userAgent(
        for: request,
        userAgentForType: .automatic,
        braveUserAgentExceptions: tab.braveUserAgentExceptions
      ),
      headerUserAgent != userAgentForType
    {
      // When changing user agent, we must cancel & restart the request
      // as the headers will contain the old user agent which may result
      // in webcompat issues if we need to hide we are Brave from the
      // domain
      var modifiedRequest = URLRequest(url: requestURL)
      modifiedRequest.setValue(
        userAgentForType,
        forHTTPHeaderField: "User-Agent"
      )

      if let url = modifiedRequest.url {
        Logger.module.debug(
          "Cancelled and recreating request to `\(url.absoluteString, privacy: .private)`"
        )
      }
      return modifiedRequest
    }

    return debouncedOrStrippedRequest(from: request, in: tab, isAdBlockEnabled: isAdBlockEnabled)
  }

  public func tab(_ tab: some TabState, alternateRequestFor request: URLRequest) -> URLRequest? {
    // Only called for main frame navigations
    guard let mainDocumentURL = request.mainDocumentURL else { return nil }
    let isAdBlockEnabled =
      tab.braveShieldsHelper?.shieldLevel(
        for: mainDocumentURL,
        considerAllShieldsOption: true
      ).isEnabled ?? true
    return debouncedOrStrippedRequest(from: request, in: tab, isAdBlockEnabled: isAdBlockEnabled)
  }

  /// Get a possible redirect request from debouncing or query param stripping
  private func debouncedOrStrippedRequest(
    from request: URLRequest,
    in tab: some TabState,
    isAdBlockEnabled: Bool
  ) -> URLRequest? {
    // Only if shields are enabled
    guard let requestURL = request.url,
      requestURL.isWebPage(includeDataURIs: false),
      isAdBlockEnabled
    else { return nil }

    // Handle Debounce
    // Only if the site (etld+1) changes
    // We also only handle `http` and `https` requests
    // Lets get the redirect chain.
    // Then we simply get all elements up until the user allows us to redirect
    // (i.e. appropriate settings are enabled for that redirect rule)
    if let debounceService = DebounceServiceFactory.get(profile: tab.profile),
      debounceService.isEnabled,
      let lastCommittedURL = tab.lastCommittedURL,
      lastCommittedURL.baseDomain != requestURL.baseDomain
    {
      if let redirectURL = debounceService.debounce(url: requestURL) {
        // For now we only allow the `Referer`. The browser will add other headers during navigation.
        var modifiedRequest = URLRequest(url: redirectURL)

        // Also strip query params if debouncing
        modifiedRequest =
          modifiedRequest.stripQueryParams(
            initiatorURL: tab.lastCommittedURL,
            redirectSourceURL: requestURL,
            isInternalRedirect: false
          ) ?? modifiedRequest

        for (headerKey, headerValue) in request.allHTTPHeaderFields ?? [:] {
          guard headerKey == "Referer" else { continue }
          modifiedRequest.setValue(headerValue, forHTTPHeaderField: headerKey)
        }

        Logger.module.debug(
          "Debouncing `\(requestURL.absoluteString)`"
        )

        return modifiedRequest
      }
    }

    // Handle query param stripping
    if let request = request.stripQueryParams(
      initiatorURL: tab.lastCommittedURL,
      redirectSourceURL: tab.redirectSourceURL,
      isInternalRedirect: tab.isInternalRedirect == true
    ) {
      Logger.module.debug(
        "Stripping query params for `\(requestURL.absoluteString)`"
      )
      return request
    }

    return nil
  }

  func recordFinishedPageLoadP3A() {
    var storage = P3ATimedStorage<Int>.pagesLoadedStorage
    storage.add(value: 1, to: Date())
    UmaHistogramRecordValueToBucket(
      "Brave.Core.PagesLoaded",
      buckets: [
        0,
        .r(1...10),
        .r(11...50),
        .r(51...100),
        .r(101...500),
        .r(501...1000),
        .r(1001...),
      ],
      value: storage.combinedValue
    )
  }
}

extension P3ATimedStorage where Value == Int {
  fileprivate static var pagesLoadedStorage: Self { .init(name: "paged-loaded", lifetimeInDays: 7) }
}

extension URLRequest {
  /// Strip any query params in the request and return a new request if anything is stripped.
  ///
  /// The `isInternalRedirect` is a true value whenever we redirected the user for debouncing or query-stripping.
  /// It's an optimization because we assume that we stripped and debounced the user fully so there should be no further stripping on the next iteration.
  ///
  /// - Parameters:
  ///   - initiatorURL: The url page the user is coming from before any redirects
  ///   - redirectSourceURL: The last redirect url that happened (the true page the user is coming from)
  ///   - isInternalRedirect: Identifies if we have internally redirected or not. More info in the description
  /// - Returns: A modified request if any stripping is to occur.
  fileprivate func stripQueryParams(
    initiatorURL: URL?,
    redirectSourceURL: URL?,
    isInternalRedirect: Bool
  ) -> URLRequest? {
    guard let requestURL = url,
      let requestMethod = httpMethod
    else { return nil }

    guard
      let strippedURL = (requestURL as NSURL).applyingQueryFilter(
        initiatorURL: initiatorURL,
        redirectSourceURL: redirectSourceURL,
        requestMethod: requestMethod,
        isInternalRedirect: isInternalRedirect
      )
    else { return nil }

    var modifiedRequest = self
    modifiedRequest.url = strippedURL
    return modifiedRequest
  }
}
