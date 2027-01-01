// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShared
import CertificateUtilities
import Data
import DesignSystem
import Foundation
import Preferences
import Shared
import Strings
import SwiftUI
import UIKit
import UserAgent
import Web

extension BrowserViewController: TabDelegate {
  public func tabWebViewDidClose(_ tab: some TabState) {
    if tab.browserData?.isInternalRedirect == true {
      // Avoid closing the tab if we cancelled the initial navigation to perform a redirect since
      // we are now performing a new request that may not cancel without user interaction.
      return
    }
    tabManager.addTabToRecentlyClosed(tab)
    tabManager.removeTab(tab)
  }

  @MainActor
  public func tab(
    _ tab: some TabState,
    contextMenuConfigurationForLinkURL linkURL: URL?
  ) async -> UIContextMenuConfiguration? {
    // Only show context menu for valid links such as `http`, `https`, `data`. Safari does not show it for anything else.
    // This is because you cannot open `javascript:something` URLs in a new page, or share it, or anything else.
    guard let url = linkURL, url.isWebPage() else {
      return UIContextMenuConfiguration(identifier: nil, previewProvider: nil, actionProvider: nil)
    }

    let actionProvider: UIContextMenuActionProvider = { [self] _ -> UIMenu? in
      var actions = [UIAction]()

      if let currentTab = self.tabManager.selectedTab {
        let isPrivate = currentTab.isPrivate

        if !isPrivate {
          let openNewTabAction = UIAction(
            title: Strings.openNewTabButtonTitle,
            image: UIImage(braveSystemNamed: "leo.browser.mobile-tab-new")
          ) { _ in
            self.addTab(url: url, inPrivateMode: false, currentTab: currentTab)
          }

          openNewTabAction.accessibilityLabel = "linkContextMenu.openInNewTab"
          actions.append(openNewTabAction)
        }

        let openNewPrivateTabAction = UIAction(
          title: Strings.openNewPrivateTabButtonTitle,
          image: UIImage(braveSystemNamed: "leo.product.private-window")
        ) { [unowned self] _ in
          if !isPrivate, Preferences.Privacy.privateBrowsingLock.value {
            self.askForLocalAuthentication { [weak self] success, error in
              if success {
                self?.addTab(url: url, inPrivateMode: true, currentTab: currentTab)
              }
            }
          } else {
            self.addTab(url: url, inPrivateMode: true, currentTab: currentTab)
          }
        }
        openNewPrivateTabAction.accessibilityLabel = "linkContextMenu.openInNewPrivateTab"

        actions.append(openNewPrivateTabAction)

        if UIApplication.shared.supportsMultipleScenes {
          if !isPrivate {
            let openNewWindowAction = UIAction(
              title: Strings.openInNewWindowTitle,
              image: UIImage(braveSystemNamed: "leo.window.tab-new")
            ) { _ in
              self.openInNewWindow(url: url, isPrivate: false)
            }

            openNewWindowAction.accessibilityLabel = "linkContextMenu.openInNewWindow"
            actions.append(openNewWindowAction)
          }

          let openNewPrivateWindowAction = UIAction(
            title: Strings.openInNewPrivateWindowTitle,
            image: UIImage(braveSystemNamed: "leo.window.tab-private")
          ) { _ in
            if !isPrivate, Preferences.Privacy.privateBrowsingLock.value {
              self.askForLocalAuthentication { [weak self] success, error in
                if success {
                  self?.openInNewWindow(url: url, isPrivate: true)
                }
              }
            } else {
              self.openInNewWindow(url: url, isPrivate: true)
            }
          }

          openNewPrivateWindowAction.accessibilityLabel = "linkContextMenu.openInNewPrivateWindow"
          actions.append(openNewPrivateWindowAction)
        }

        let copyAction = UIAction(
          title: Strings.copyLinkActionTitle,
          image: UIImage(braveSystemNamed: "leo.copy"),
          handler: UIAction.deferredActionHandler { _ in
            UIPasteboard.general.url = url as URL
          }
        )
        copyAction.accessibilityLabel = "linkContextMenu.copyLink"
        actions.append(copyAction)

        if let service = URLSanitizerServiceFactory.get(profile: currentTab.profile) {
          let copyCleanLinkAction = UIAction(
            title: Strings.copyCleanLink,
            image: UIImage(braveSystemNamed: "leo.copy.clean"),
            handler: UIAction.deferredActionHandler { _ in
              let cleanedURL = service.sanitize(url: url) ?? url
              UIPasteboard.general.url = cleanedURL
            }
          )
          copyCleanLinkAction.accessibilityLabel = "linkContextMenu.copyCleanLink"
          actions.append(copyCleanLinkAction)
        }

        let shareAction = UIAction(
          title: Strings.shareLinkActionTitle,
          image: UIImage(braveSystemNamed: "leo.share.macos")
        ) { _ in
          // The tab share sheet downloads the displayed document via `ShareableDocument` so that
          // functions like "Save to Files" are available and the file is attached to emails, etc.
          // A link is not the tab's displayed content so that path does not apply here.
          self.presentActivityViewController(
            url,
            tab: self.tabManager.selectedTab,
            source: .init(
              view: self.view,
              rect: self.view.convert(
                self.topToolbar.shareButton.frame,
                from: self.topToolbar.shareButton.superview
              ),
              arrowDirection: .any
            )
          )
        }
        shareAction.accessibilityLabel = "linkContextMenu.share"
        actions.append(shareAction)

        let linkPreview = Preferences.General.enableLinkPreview.value

        let linkPreviewTitle =
          linkPreview ? Strings.hideLinkPreviewsActionTitle : Strings.showLinkPreviewsActionTitle
        let linkPreviewAction = UIAction(
          title: linkPreviewTitle,
          image: UIImage(braveSystemNamed: linkPreview ? "leo.eye.off" : "leo.eye.on")
        ) { _ in
          Preferences.General.enableLinkPreview.value.toggle()
        }

        actions.append(linkPreviewAction)
      }

      let formattedURL = URLFormatter.formatURL(
        url.absoluteString,
        formatTypes: [.omitDefaults, .omitTrivialSubdomains],
        unescapeOptions: .normal
      )
      return UIMenu(title: formattedURL, children: actions)
    }

    let linkPreview: UIContextMenuContentPreviewProvider? = { [unowned self, weak tab] in
      guard let tab else { return nil }
      return LinkPreviewViewController(
        url: url,
        for: tab,
        policyDecider: self,
        tabDelegate: self,
        downloadDelegate: self
      )
    }

    let linkPreviewProvider = Preferences.General.enableLinkPreview.value ? linkPreview : nil
    return UIContextMenuConfiguration(
      identifier: nil,
      previewProvider: linkPreviewProvider,
      actionProvider: actionProvider
    )
  }

  public func tab(
    _ tab: some TabState,
    contextMenuWithLinkURL linkURL: URL?,
    willCommitWithAnimator animator: (any UIContextMenuInteractionCommitAnimating)?
  ) {
    guard let linkURL else { return }
    tab.loadRequest(URLRequest(url: linkURL))
  }

  @MainActor
  public func tab(
    _ tab: some TabState,
    requestMediaCapturePermissionsFor type: WebMediaCaptureType
  ) async -> WebPermissionDecision {
    guard let origin = tab.lastCommittedURL?.origin, tab === tabManager.selectedTab else {
      return .deny
    }

    let presentAlert: (CheckedContinuation<WebPermissionDecision, Never>) -> Void = {
      [weak self] contination in
      guard let self = self else { return }

      let titleFormat: String = {
        switch type {
        case .camera:
          return Strings.requestCameraPermissionPrompt
        case .microphone:
          return Strings.requestMicrophonePermissionPrompt
        case .cameraAndMicrophone:
          return Strings.requestCameraAndMicrophonePermissionPrompt
        @unknown default:
          return Strings.requestCaptureDevicePermissionPrompt
        }
      }()
      let title = String.localizedStringWithFormat(titleFormat, origin.host)
      let alertController = BrowserAlertController(
        title: title,
        message: nil,
        preferredStyle: .alert
      )
      tab.shownPromptAlert = alertController

      alertController.addAction(
        .init(
          title: Strings.requestCaptureDevicePermissionAllowButtonTitle,
          style: .default,
          handler: { _ in
            contination.resume(returning: .grant)
          }
        )
      )
      alertController.addAction(
        .init(
          title: Strings.CancelString,
          style: .cancel,
          handler: { _ in
            contination.resume(returning: .deny)
          }
        )
      )
      alertController.dismissedWithoutAction = {
        contination.resume(returning: .prompt)
      }

      self.present(alertController, animated: true)
    }

    return await withCheckedContinuation { continuation in
      if let presentedViewController = presentedViewController as? BrowserAlertController {
        presentedViewController.dismiss(animated: true) {
          presentAlert(continuation)
        }
      } else {
        presentAlert(continuation)
      }
    }
  }

  @MainActor
  public func tab(
    _ tab: some TabState,
    runJavaScriptAlertPanelWithMessage message: String,
    pageURL: URL?
  ) async {
    guard tab === tabManager.selectedTab,
      case (let origin, let title)? = javaScriptDialogOriginAndTitle(tab: tab, pageURL: pageURL)
    else {
      return
    }
    await withCheckedContinuation { continuation in
      let completionHandler: () -> Void = {
        continuation.resume()
      }
      var messageAlert = MessageAlert(
        title: title,
        message: message,
        origin: origin,
        completionHandler: completionHandler,
        suppressHandler: nil
      )
      handleAlert(tab: tab, origin: origin, alert: &messageAlert) {
        completionHandler()
      }
    }
  }

  @MainActor
  public func tab(
    _ tab: some TabState,
    runJavaScriptConfirmPanelWithMessage message: String,
    pageURL: URL?
  ) async -> Bool {
    guard tab === tabManager.selectedTab,
      case (let origin, let title)? = javaScriptDialogOriginAndTitle(tab: tab, pageURL: pageURL)
    else {
      return false
    }
    return await withCheckedContinuation { continuation in
      let completionHandler: (Bool) -> Void = { result in
        continuation.resume(returning: result)
      }
      var confirmAlert = ConfirmPanelAlert(
        title: title,
        message: message,
        origin: origin,
        completionHandler: completionHandler,
        suppressHandler: nil
      )
      handleAlert(tab: tab, origin: origin, alert: &confirmAlert) {
        completionHandler(false)
      }
    }
  }

  @MainActor
  public func tab(
    _ tab: some TabState,
    runJavaScriptConfirmPanelWithPrompt prompt: String,
    defaultText: String?,
    pageURL: URL?
  ) async -> String? {
    guard tab === tabManager.selectedTab,
      case (let origin, let title)? = javaScriptDialogOriginAndTitle(tab: tab, pageURL: pageURL)
    else {
      return nil
    }
    return await withCheckedContinuation { continuation in
      let completionHandler: (String?) -> Void = { result in
        continuation.resume(returning: result)
      }
      var textInputAlert = TextInputAlert(
        title: title,
        message: prompt,
        origin: origin,
        completionHandler: completionHandler,
        defaultText: defaultText,
        suppressHandler: nil
      )
      handleAlert(tab: tab, origin: origin, alert: &textInputAlert) {
        completionHandler(nil)
      }
    }
  }

  public func tab(_ tab: some TabState, shouldBlockJavaScriptForRequest request: URLRequest) -> Bool
  {
    guard let documentTargetURL = request.mainDocumentURL else { return false }
    return tab.braveShieldsHelper?.isShieldExpected(
      for: documentTargetURL,
      shield: .noScript,
      considerAllShieldsOption: true
    ) ?? false
  }

  public func tab(
    _ tab: some TabState,
    shouldBlockUniversalLinksForRequest request: URLRequest
  ) -> Bool {
    let isYouTubeLoad = request.mainDocumentURL?.isYouTubeURL ?? false
    if tab.isPrivate || !Preferences.General.followUniversalLinks.value
      || (Preferences.General.keepYouTubeInBrave.value && isYouTubeLoad)
    {
      return true
    }
    return false
  }

  private class LookupMenuReplacement: UIMenu {
    convenience init(lookupMenu: UIMenu, searchWebAction: UIAction? = nil) {
      self.init(
        title: lookupMenu.title,
        image: lookupMenu.image,
        identifier: lookupMenu.identifier,
        options: lookupMenu.options,
        children: lookupMenu.children + [searchWebAction].compactMap { $0 }
      )
    }

    override func replacingChildren(_ newChildren: [UIMenuElement]) -> UIMenu {
      // The lookup menu calls this to add the "Search Web" action, which we want to remove. So this
      // method is overridden to do nothing
      return self
    }
  }

  public func tab(_ tab: some TabState, buildEditMenuWithBuilder builder: any UIMenuBuilder) {
    // We only want to show Force Paste if the regular Paste command is available
    let responder = UIView.findSubViewWithFirstResponder(tab.view)
    let canPaste = responder?.canPerformAction(#selector(paste(_:)), withSender: responder) == true
    let forcePaste = UIAction(
      title: Strings.forcePaste,
      attributes: !canPaste ? .hidden : []
    ) { [weak tab] _ in
      guard let tab else { return }
      if let string = UIPasteboard.general.string {
        if FeatureList.kUseProfileWebViewConfiguration.enabled {
          tab.forcePaste?.forcePasteIntoActiveElement(contents: string)
        } else {
          tab.evaluateJavaScript(
            functionName: "window.__firefox__.forcePaste",
            args: [string, UserScriptManager.securityToken],
            contentWorld: .defaultClient
          ) { _, _ in }
        }
      }
    }
    if let lookupMenu = builder.menu(for: .lookup) {
      // JavaScript selection does not work when WKWebView renders a PDF directly.
      // Exclude the entire lookup menu to since we are not adding "Search with Brave".
      let searchWithBrave: UIAction? =
        tab.contentsMimeType == MIMEType.pdf
        ? nil
        : UIAction(title: Strings.searchWithBrave) { [weak tab, weak self] _ in
          tab?.evaluateJavaScript(
            functionName: "getSelection().toString",
            contentWorld: .defaultClient
          ) {
            result,
            _ in
            guard let tab, let selectedText = result as? String else { return }
            self?.didSelectSearchWithBrave(selectedText, tab: tab)
          }
        }
      builder.replace(
        menu: .lookup,
        with: LookupMenuReplacement(
          lookupMenu: lookupMenu,
          searchWebAction: searchWithBrave
        )
      )
    }
    if #available(iOS 26, *) {
      builder.insertElements([forcePaste], afterCommand: #selector(paste(_:)))
    } else {
      builder.insertSibling(
        UIMenu(options: .displayInline, children: [forcePaste]),
        afterMenu: .standardEdit
      )
    }
  }
}

extension BrowserViewController {
  private func didSelectSearchWithBrave(_ selectedText: String, tab: some TabState) {
    let engine = profile.searchEngines.defaultEngine(
      forType: tab.isPrivate ? .privateMode : .standard
    )

    guard let url = engine?.searchURLForQuery(selectedText) else {
      assertionFailure("If this returns nil, investigate why and add proper handling or commenting")
      return
    }

    tabManager.addTabAndSelect(
      URLRequest(url: url),
      afterTab: tab,
      isPrivate: tab.isPrivate
    )

    if !privateBrowsingManager.isPrivateBrowsing {
      RecentSearch.addItem(type: .text, text: selectedText, websiteUrl: url.absoluteString)
    }
  }
  fileprivate func addTab(url: URL, inPrivateMode: Bool, currentTab: some TabState) {
    let tab = self.tabManager.addTab(
      URLRequest(url: url),
      afterTab: currentTab,
      isPrivate: inPrivateMode
    )
    if inPrivateMode && !privateBrowsingManager.isPrivateBrowsing {
      self.tabManager.selectTab(tab)
    } else {
      // We're not showing the top tabs; show a toast to quick switch to the fresh new tab.
      let toast = ButtonToast(
        labelText: Strings.contextMenuButtonToastNewTabOpenedLabelText,
        buttonText: Strings.contextMenuButtonToastNewTabOpenedButtonText,
        completion: { [weak self, weak tab] buttonPressed in
          guard let self, let tab else { return }
          if buttonPressed {
            self.tabManager.selectTab(tab)
          }
        }
      )
      self.show(toast: toast)
    }
    self.toolbarVisibilityViewModel.toolbarState = .expanded
  }

  func suppressJSAlerts(tab: some TabState) {
    let script = """
      window.alert=window.confirm=window.prompt=function(n){},
      [].slice.apply(document.querySelectorAll('iframe')).forEach(function(n){if(n.contentWindow != window){n.contentWindow.alert=n.contentWindow.confirm=n.contentWindow.prompt=function(n){}}})
      """
    tab.evaluateJavaScript(
      functionName: script,
      contentWorld: .defaultClient,
      asFunction: false
    )
  }

  /// Resolves the origin and title to use for a JavaScript dialog. A `nil` `pageURL` means the
  /// dialog came from an embedded frame with an opaque origin, so it is attributed to the main
  /// frame's origin but titled generically rather than displaying that origin.
  private func javaScriptDialogOriginAndTitle(
    tab: some TabState,
    pageURL: URL?
  ) -> (URLOrigin, String?)? {
    if let pageURL {
      let origin = pageURL.origin
      return origin.isOpaque ? nil : (origin, origin.serialized)
    }
    guard let origin = tab.lastCommittedURL?.origin, !origin.isOpaque else {
      return nil
    }
    return (origin, Strings.javaScriptDialogEmbeddedPageTitle)
  }

  func handleAlert<T: JSAlertInfo>(
    tab: some TabState,
    origin: URLOrigin,
    alert: inout T,
    completionHandler: @escaping () -> Void
  ) {
    guard let tabData = tab.browserData else {
      completionHandler()
      return
    }

    if origin.isOpaque {
      completionHandler()
      return
    }

    if tabData.blockAllAlerts {
      suppressJSAlerts(tab: tab)
      tab.browserData?.cancelQueuedAlerts()
      completionHandler()
      return
    }

    tabData.alertShownCount += 1
    let suppressBlock: JSAlertInfo.SuppressHandler = { [unowned self, weak tab] suppress in
      guard let tab else { return }
      if suppress {
        func suppressDialogues(_: UIAlertAction) {
          self.suppressJSAlerts(tab: tab)
          tab.blockAllAlerts = true
          tab.browserData?.cancelQueuedAlerts()
          completionHandler()
        }
        // Show confirm alert here.
        let suppressSheet = UIAlertController(
          title: nil,
          message: Strings.suppressAlertsActionMessage,
          preferredStyle: .actionSheet
        )
        suppressSheet.addAction(
          UIAlertAction(
            title: Strings.suppressAlertsActionTitle,
            style: .destructive,
            handler: suppressDialogues
          )
        )
        suppressSheet.addAction(
          UIAlertAction(
            title: Strings.cancelButtonTitle,
            style: .cancel,
            handler: { _ in
              completionHandler()
            }
          )
        )
        if UIDevice.current.userInterfaceIdiom == .pad,
          let popoverController = suppressSheet.popoverPresentationController
        {
          popoverController.sourceView = self.view
          popoverController.sourceRect = CGRect(
            x: self.view.bounds.midX,
            y: self.view.bounds.midY,
            width: 0,
            height: 0
          )
          popoverController.permittedArrowDirections = []
        }

        tab.shownPromptAlert = suppressSheet
        self.present(suppressSheet, animated: true)
      } else {
        completionHandler()
      }
    }
    alert.suppressHandler = tabData.alertShownCount > 1 ? suppressBlock : nil
    if tabManager.selectedTab === tab {
      let controller = alert.alertController()
      controller.delegate = self
      tab.shownPromptAlert = controller

      present(controller, animated: true)
    } else {
      tab.browserData?.queueJavascriptAlertPrompt(alert)
    }
  }

  public func tab(
    _ tab: some TabState,
    didRequestHTTPAuthFor protectionSpace: URLProtectionSpace,
    proposedCredential credential: URLCredential?
  ) async -> URLCredential? {
    await withCrossOriginPromptProtection(tab: tab, host: protectionSpace.host) {
      do {
        let resolvedCredential = try await Authenticator.handleAuthRequest(
          self,
          credential: credential,
          protectionSpace: protectionSpace
        ).credentials
        return resolvedCredential
      } catch {
        return nil
      }
    }
  }

  public func tab(
    _ tab: some TabState,
    didRequestClientCertificateFor protectionSpace: URLProtectionSpace
  ) async -> SecIdentity? {
    let certificates = clientCertificateStore.certificates
    // Nothing to offer, so continue without a certificate as before rather than showing a prompt.
    guard !certificates.isEmpty else { return nil }

    // Private tabs never use or store remembered choices.
    let isPrivate = tab.isPrivate
    if !isPrivate,
      let remembered = clientCertificateStore.rememberedCertificate(for: protectionSpace)
    {
      return remembered.identity
    }

    // Private and normal tabs keep separate "don't ask again for now" state.
    let site = (isPrivate ? "private:" : "") + ClientCertificateStore.siteKey(for: protectionSpace)
    let choice = await clientCertificatePrompts.choice(for: site) { [weak self] in
      guard let self else { return .noCertificate }
      return await withCrossOriginPromptProtection(tab: tab, host: protectionSpace.host) {
        await self.presentClientCertificatePicker(
          host: protectionSpace.host,
          certificates: certificates,
          allowsRemembering: !isPrivate
        )
      }
    }
    if let certificate = choice.certificate, choice.remember, !isPrivate {
      clientCertificateStore.remember(certificate, for: protectionSpace)
    }
    return choice.certificate?.identity
  }

  private func presentClientCertificatePicker(
    host: String,
    certificates: [ClientCertificate],
    allowsRemembering: Bool
  ) async -> ClientCertificatePromptQueue.Choice {
    await withCheckedContinuation { continuation in
      var didResume = false
      var didRequestDismissal = false
      weak var presentedPicker: UIViewController?
      func finish(_ certificate: ClientCertificate?, remember: Bool) {
        guard !didResume else { return }
        didResume = true
        continuation.resume(returning: .init(certificate: certificate, remember: remember))
      }
      let controller = UIHostingController(
        rootView: ClientCertificatePickerView(
          host: host,
          certificates: certificates,
          allowsRemembering: allowsRemembering
        ) { certificate, remember in
          // Answer once the sheet is gone, so the next prompt never overlaps this one. Later calls
          // (another tap, or onDisappear) are ignored while it closes.
          guard !didRequestDismissal else { return }
          if let picker = presentedPicker, picker.presentingViewController != nil,
            !picker.isBeingDismissed
          {
            didRequestDismissal = true
            picker.dismiss(animated: true) { finish(certificate, remember: remember) }
          } else {
            // Already swiped away.
            finish(certificate, remember: remember)
          }
        }
      )
      presentedPicker = controller
      if let sheet = controller.sheetPresentationController {
        sheet.detents = [.medium(), .large()]
        sheet.prefersGrabberVisible = true
      }
      // Present above anything already shown (e.g. settings). If that is still animating away,
      // present once it's gone, as UIKit can't present on a controller being dismissed.
      func presentOnTop() {
        var presenter: UIViewController = self
        while let presented = presenter.presentedViewController, !presented.isBeingDismissed {
          presenter = presented
        }
        if let dismissing = presenter.presentedViewController,
          let coordinator = dismissing.transitionCoordinator
        {
          coordinator.animate(alongsideTransition: nil) { _ in presentOnTop() }
          return
        }
        presenter.present(controller, animated: true)
      }
      presentOnTop()
    }
  }

  /// Shows `tab` while `prompt` runs. When `host` isn't the page's host, the page and its URL are
  /// hidden so neither can be mistaken for the origin making the request.
  private func withCrossOriginPromptProtection<T>(
    tab: some TabState,
    host: String,
    _ prompt: () async -> T
  ) async -> T {
    // The challenge may come from a background tab, so ensure it's the one visible.
    tabManager.selectTab(tab)

    let isHidden = tab.view.isHidden
    defer { tab.view.isHidden = isHidden }

    if host != tab.visibleURL?.host {
      tab.view.isHidden = true
      tab.isDisplayingCrossOriginBasicAuthPrompt = true
      toolbarState.isDisplayingCrossOriginBasicAuthPrompt = true
    }
    defer {
      tab.isDisplayingCrossOriginBasicAuthPrompt = false
      toolbarState.isDisplayingCrossOriginBasicAuthPrompt =
        tabManager.selectedTab?.browserData?.isDisplayingCrossOriginBasicAuthPrompt == true
    }

    return await prompt()
  }

  public func tab(
    _ tab: some TabState,
    createTabForOpeningURL url: URL,
    inBackground: Bool
  ) -> (any TabState)? {
    let tab = tabManager.addTab(
      afterTab: tab,
      isPrivate: privateBrowsingManager.isPrivateBrowsing
    )
    if !inBackground {
      if let selectedTab = tabManager.selectedTab {
        screenshotHelper.takeScreenshot(selectedTab)
      }
      tabManager.selectTab(tab)
    }
    return tab
  }

  public func tab(
    _ tab: some TabState,
    createNewTabWithRequest request: URLRequest,
    isUserInitiated: Bool
  ) -> (any TabState)? {
    // Chromium already drops invalid non-empty URLs so this should only be nil if the URL is empty
    // Treat a nil URL (e.g. `window.open("")`) as about:blank
    guard let navigationURL = request.url ?? URL(string: "about:blank"),
      isUserInitiated || profileController.defaultHostContentSettings.popupsAllowed,
      navigationURL.shouldRequestBeOpenedAsPopup()
    else {
      print("Denying popup from request: \(request); is user initiated: \(isUserInitiated)")
      return nil
    }

    if let currentTab = tabManager.selectedTab {
      screenshotHelper.takeScreenshot(currentTab)
    }

    // If the page uses `window.open()` or `[target="_blank"]`, open the page in a new tab.
    // IMPORTANT!!: WebKit will perform the `URLRequest` automatically!! Attempting to do
    // the request here manually leads to incorrect results!!
    let newTab = tabManager.addPopupForParentTab(tab)

    newTab.setLastKnownURL(URL(string: "about:blank"))

    toolbarVisibilityViewModel.toolbarState = .expanded

    // When a child tab is being selected, dismiss any popups on the parent tab
    tab.shownPromptAlert?.dismiss(animated: false)
    // Select the tab immediately, the web view will be created at different times depending on
    // the TabState implementation
    tabManager.selectTab(newTab)

    return newTab
  }

  public func tab(
    _ tab: some TabState,
    userAgentForType type: UserAgentType,
    request: URLRequest
  ) -> String? {
    userAgent(
      for: request,
      userAgentForType: type,
      braveUserAgentExceptions: tab.braveUserAgentExceptions
    )
  }

  public func tab(_ tab: some TabState, defaultUserAgentTypeForURL url: URL) -> UserAgentType {
    return profileController.defaultHostContentSettings.defaultPageMode == .desktop
      ? .desktop : .mobile
  }
}
