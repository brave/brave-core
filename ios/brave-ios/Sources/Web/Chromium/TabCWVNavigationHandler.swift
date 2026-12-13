// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore

class TabCWVNavigationHandler: NSObject, BraveWebViewNavigationDelegate {
  private weak var tab: ChromiumTabState?

  init(tab: ChromiumTabState) {
    self.tab = tab
  }

  public func webView(
    _ webView: CWVWebView,
    shouldBlockJavaScriptFor request: URLRequest
  ) -> Bool {
    guard let tab, let delegate = tab.delegate else { return false }
    return delegate.tab(tab, shouldBlockJavaScriptForRequest: request)
  }

  public func webView(
    _ webView: CWVWebView,
    shouldBlockUniversalLinksFor request: URLRequest
  ) -> Bool {
    guard let tab, let delegate = tab.delegate else { return false }
    return delegate.tab(tab, shouldBlockUniversalLinksForRequest: request)
  }

  public func webView(
    _ webView: CWVWebView,
    alternateRequestFor request: URLRequest
  ) -> URLRequest? {
    guard let tab, let delegate = tab.delegate else { return nil }
    return delegate.tab(tab, alternateRequestFor: request)
  }

  func webView(
    _ webView: CWVWebView,
    userAgentForUserAgentType userAgentType: CWVUserAgentType,
    request: URLRequest
  ) -> String? {
    guard let tab, let delegate = tab.delegate else { return nil }
    return delegate.tab(tab, userAgentForType: .init(userAgentType), request: request)
  }

  public func webView(
    _ webView: CWVWebView,
    didRequestHTTPAuthFor protectionSpace: URLProtectionSpace,
    proposedCredential: URLCredential,
    completionHandler handler: @escaping (String?, String?) -> Void
  ) {
    Task { @MainActor in
      guard let tab, let delegate = tab.delegate else {
        handler(nil, nil)
        return
      }
      let resolvedCredential = await delegate.tab(
        tab,
        didRequestHTTPAuthFor: protectionSpace,
        proposedCredential: proposedCredential
      )
      handler(resolvedCredential?.user, resolvedCredential?.password)
    }
  }

  public func webViewDidStartNavigation(_ webView: CWVWebView) {
    guard let tab else { return }
    tab.didStartNavigation()
  }

  public func webView(
    _ webView: CWVWebView,
    decidePolicyFor navigationAction: BraveNavigationAction,
    decisionHandler: @escaping (CWVNavigationActionPolicy, Error?) -> Void
  ) {
    guard let tab else { return }
    let navigationType: WebNavigationType = {
      if navigationAction.navigationType.contains(.forwardBack) {
        return .backForward
      }
      switch navigationAction.navigationType.coreType {
      case .link:
        return .linkActivated
      case .reload:
        return .reload
      case .formSubmit:
        return .formSubmitted
      default:
        return .other
      }
    }()

    let coreType = navigationAction.navigationType.coreType
    let isBrowserInitiated =
      navigationAction.navigationType.contains(.fromAddressBar)
      || navigationAction.navigationType.contains(.forwardBack)
      || coreType == .typed
      || coreType == .autoBookmark
      || coreType == .generated
      || coreType == .reload
      || coreType == .keyword
      || coreType == .keywordGenerated

    Task { @MainActor in
      let policy = await tab.shouldAllowRequest(
        navigationAction.request,
        requestInfo: .init(
          navigationType: navigationType,
          isMainFrame: navigationAction.isTargetFrameMain,
          isNewWindow: navigationAction.navigationType == .newWindow,
          isUserInitiated: navigationAction.isUserInitiated,
          isCrossOriginFrame: navigationAction.isTargetFrameCrossOrigin,
          isCrossOriginWindow: navigationAction.isTargetWindowCrossOrigin,
          hasUserTappedRecently: navigationAction.hasTappedRecently,
          isBrowserInitiated: isBrowserInitiated
        )
      )
      switch policy {
      case .allow:
        decisionHandler(.allow, nil)
      case .cancel:
        decisionHandler(.cancel, nil)
      case .cancelAndDisplayError(let error):
        decisionHandler(.cancel, error)
      }
    }
  }

  public func webViewDidCommitNavigation(_ webView: CWVWebView) {
    guard let tab else { return }

    if let wkWebView = webView.internalWebView {
      let isBlank = webView.lastCommittedURL?.scheme == "about"
      wkWebView.isOpaque = !isBlank
      wkWebView.backgroundColor = isBlank ? UIColor.systemBackground : nil
    }

    tab.isRestoring = false
    tab.didCommitNavigation()
  }

  func webViewDidCommitSameDocumentNavigation(_ webView: CWVWebView) {
    tab?.didCommitSameDocumentNavigation()
  }

  public func webViewDidRedirectNavigation(_ webView: CWVWebView) {
    guard let tab else { return }
    tab.didRedirectNavigation()
  }

  public func webView(
    _ webView: CWVWebView,
    decidePolicyFor navigationResponse: CWVNavigationResponse,
    decisionHandler: @escaping (CWVNavigationResponsePolicy) -> Void
  ) {
    guard let tab else { return }
    Task { @MainActor in
      let policy = await tab.shouldAllowResponse(
        navigationResponse.response,
        responseInfo: .init(isForMainFrame: navigationResponse.isForMainFrame)
      )
      decisionHandler(policy == .allow ? .allow : .cancel)
    }
  }

  public func webViewDidFinishNavigation(_ webView: CWVWebView) {
    guard let tab else { return }
    tab.didFinishNavigation()
  }

  public func webView(_ webView: CWVWebView, didFailNavigationWithError error: any Error) {
    guard let tab else { return }
    tab.didFailNavigation(with: error)
  }

  func webViewWebContentProcessDidTerminate(_ webView: CWVWebView) {
    tab?.renderProcessTerminated()
  }

  public func webView(_ webView: CWVWebView, didRequestDownloadWith task: CWVDownloadTask) {
    guard let tab else { return }
    let pendingDownload = ChromiumDownload(
      downloadTask: task,
      didFinish: { [weak tab] download, error in
        guard let tab else { return }
        tab.downloadDelegate?.tab(tab, didFinishDownload: download, error: error)
      }
    )
    tab.downloadDelegate?.tab(tab, didCreateDownload: pendingDownload)
  }

  func webView(_ webView: CWVWebView, frameDidBecomeAvailable frame: BraveWebFrame) {
    tab?.frameDidBecomeAvailable(
      frame: .init(
        frameID: frame.frameID,
        isMainFrame: frame.isMainFrame,
        originURL: frame.securityOrigin.url,
        url: frame.url
      )
    )
  }
}
