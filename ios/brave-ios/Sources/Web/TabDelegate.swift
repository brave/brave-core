// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Foundation
import UIKit
import WebKit

/// A protocol that tells an object about web UI related events happening
///
/// `WKWebView` specific things should not be accessed from these methods, if you need to access
/// the underlying web view, you should only access it via `Tab`
public protocol TabDelegate: AnyObject {
  func tabWebViewDidClose(_ tab: some TabState)
  func tab(
    _ tab: some TabState,
    contextMenuConfigurationForLinkURL linkURL: URL?
  ) async -> UIContextMenuConfiguration?
  func tab(
    _ tab: some TabState,
    contextMenuWithLinkURL linkURL: URL?,
    willCommitWithAnimator animator: UIContextMenuInteractionCommitAnimating?
  )
  func tab(
    _ tab: some TabState,
    requestMediaCapturePermissionsFor type: WebMediaCaptureType
  ) async -> WebPermissionDecision
  /// `pageURL` is `nil` when the dialog originates from a frame with an opaque origin, such as a
  /// sandboxed iframe or a `data:` URL.
  func tab(
    _ tab: some TabState,
    runJavaScriptAlertPanelWithMessage message: String,
    pageURL: URL?
  ) async
  /// `pageURL` is `nil` when the dialog originates from a frame with an opaque origin, such as a
  /// sandboxed iframe or a `data:` URL.
  func tab(
    _ tab: some TabState,
    runJavaScriptConfirmPanelWithMessage message: String,
    pageURL: URL?
  ) async -> Bool
  /// `pageURL` is `nil` when the dialog originates from a frame with an opaque origin, such as a
  /// sandboxed iframe or a `data:` URL.
  func tab(
    _ tab: some TabState,
    runJavaScriptConfirmPanelWithPrompt prompt: String,
    defaultText: String?,
    pageURL: URL?
  ) async -> String?
  func tab(
    _ tab: some TabState,
    didRequestHTTPAuthFor protectionSpace: URLProtectionSpace,
    proposedCredential credential: URLCredential?
  ) async -> URLCredential?
  func tab(
    _ tab: some TabState,
    createNewTabWithRequest request: URLRequest,
    isUserInitiated: Bool
  ) -> (any TabState)?
  /// Called when the page or a tab helper requests a URL be opened in a new
  /// tab. The URL is loaded into the returned tab by the caller.
  func tab(
    _ tab: some TabState,
    createTabForOpeningURL url: URL,
    inBackground: Bool
  ) -> (any TabState)?
  func tab(_ tab: some TabState, shouldBlockJavaScriptForRequest request: URLRequest) -> Bool
  /// Decides whether or not lockdown mode should be enabled on the resulting
  /// page. Return nil to keep the default behavior (OS-level and browser-level
  /// lockdown mode).
  func tab(
    _ tab: some TabState,
    shouldEnableLockdownModeForRequest request: URLRequest
  ) -> Bool?
  func tab(_ tab: some TabState, shouldBlockUniversalLinksForRequest request: URLRequest) -> Bool
  /// Returns a replacement request to use for a main frame navigation's main resource load
  func tab(_ tab: some TabState, alternateRequestFor request: URLRequest) -> URLRequest?
  func tab(_ tab: some TabState, buildEditMenuWithBuilder builder: any UIMenuBuilder)
  func tab(_ tab: some TabState, defaultUserAgentTypeForURL url: URL) -> UserAgentType
  func tab(
    _ tab: some TabState,
    userAgentForType type: UserAgentType,
    request: URLRequest
  ) -> String?
}

/// Media device capture types that a web page may request
public enum WebMediaCaptureType {
  case camera
  case microphone
  case cameraAndMicrophone
}

/// Permission decisions for responding to various permission prompts
public enum WebPermissionDecision {
  case prompt
  case grant
  case deny
}

extension TabDelegate {
  public func tab(
    _ tab: some TabState,
    createNewTabWithRequest request: URLRequest,
    isUserInitiated: Bool
  ) -> (any TabState)? {
    return nil
  }

  public func tab(
    _ tab: some TabState,
    createTabForOpeningURL url: URL,
    inBackground: Bool
  ) -> (any TabState)? {
    return nil
  }

  public func tabWebViewDidClose(_ tab: some TabState) {}

  public func tab(
    _ tab: some TabState,
    contextMenuConfigurationForLinkURL linkURL: URL?
  ) async -> UIContextMenuConfiguration? {
    return nil
  }

  public func tab(
    _ tab: some TabState,
    contextMenuWithLinkURL linkURL: URL?,
    willCommitWithAnimator animator: UIContextMenuInteractionCommitAnimating?
  ) {}

  public func tab(
    _ tab: some TabState,
    requestMediaCapturePermissionsFor type: WebMediaCaptureType
  ) async -> WebPermissionDecision {
    return .prompt
  }

  public func tab(
    _ tab: some TabState,
    runJavaScriptAlertPanelWithMessage message: String,
    pageURL: URL?
  ) async {}

  public func tab(
    _ tab: some TabState,
    runJavaScriptConfirmPanelWithMessage message: String,
    pageURL: URL?
  ) async -> Bool {
    return false
  }

  public func tab(
    _ tab: some TabState,
    runJavaScriptConfirmPanelWithPrompt prompt: String,
    defaultText: String?,
    pageURL: URL?
  ) async -> String? {
    return nil
  }

  public func tab(
    _ tab: some TabState,
    didRequestHTTPAuthFor protectionSpace: URLProtectionSpace,
    proposedCredential credential: URLCredential?
  ) async -> URLCredential? {
    return nil
  }

  public func tab(_ tab: some TabState, shouldBlockJavaScriptForRequest request: URLRequest) -> Bool
  {
    return false
  }

  public func tab(_ tab: some TabState, alternateRequestFor request: URLRequest) -> URLRequest? {
    return nil
  }

  public func tab(
    _ tab: some TabState,
    shouldEnableLockdownModeForRequest request: URLRequest
  ) -> Bool? {
    return nil
  }

  public func tab(
    _ tab: some TabState,
    shouldBlockUniversalLinksForRequest request: URLRequest
  ) -> Bool {
    return false
  }

  public func tab(_ tab: some TabState, defaultUserAgentTypeForURL url: URL) -> UserAgentType {
    return .mobile
  }

  public func tab(
    _ tab: some TabState,
    userAgentForType type: UserAgentType,
    request: URLRequest
  ) -> String? {
    return nil
  }

  public func tab(
    _ tab: some TabState,
    buildEditMenuWithBuilder builder: any UIMenuBuilder
  ) {}
}
