// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShared
import BraveStrings
import Foundation
import OSLog
import PassKit
import SafariServices
import Shared
import UniformTypeIdentifiers
import Web
import WebKit

extension UTType {
  static let textCalendar = UTType(mimeType: "text/calendar")!  // Not the same as `calendarEvent`
  static let mobileConfiguration = UTType(mimeType: "application/x-apple-aspen-config")!
}

extension TabDataValues {
  private struct PendingVCardDownloadOriginKey: TabDataKey {
    static var defaultValue: URLOrigin? { nil }
  }

  /// The top-level page origin that was displayed when an in-progress vCard download started.
  ///
  /// Used to ensure the contact UI is only presented if the user is still viewing the same site
  /// that triggered the download.
  fileprivate var pendingVCardDownloadOrigin: URLOrigin? {
    get { self[PendingVCardDownloadOriginKey.self] }
    set { self[PendingVCardDownloadOriginKey.self] = newValue }
  }
}

extension BrowserViewController: TabDownloadDelegate {
  public func tab(_ tab: some TabState, didCreateDownload download: Download) {
    guard tab.isVisible else {
      download.cancel()
      return
    }

    /// Safari Controller
    let mimeTypesThatRequireSFSafariViewControllerHandling: [UTType] = [
      .textCalendar,
      .mobileConfiguration,
    ]

    let mimeTypesThatRequireSFSafariViewControllerHandlingTexts: [UTType: (String, String)] = [
      .textCalendar: (
        Strings.openTextCalendarAlertTitle, Strings.openTextCalendarAlertDescription
      ),
      .mobileConfiguration: (
        Strings.openMobileConfigurationAlertTitle, Strings.openMobileConfigurationAlertDescription
      ),
    ]

    // SFSafariViewController only supports http/https links
    if let url = download.originalURL,
      url.isWebPage(includeDataURIs: false),
      tab === tabManager.selectedTab,
      let mimeType = UTType(mimeType: download.mimeType),
      mimeTypesThatRequireSFSafariViewControllerHandling.contains(mimeType),
      let (alertTitle, alertMessage) = mimeTypesThatRequireSFSafariViewControllerHandlingTexts[
        mimeType
      ]
    {
      // Do what Chromium does: https://source.chromium.org/chromium/chromium/src/+/main:ios/chrome/browser/download/ui_bundled/safari_download_coordinator.mm;l=100;bpv=1;bpt=1?q=presentMobileConfigAlertFromURL&ss=chromium%2Fchromium%2Fsrc
      // and present an alert before showing the Safari View Controller
      let alert = UIAlertController(
        title: alertTitle,
        message: String.init(
          format: alertMessage,
          url.absoluteString
        ),
        preferredStyle: .alert
      )
      alert.addAction(
        UIAlertAction(title: Strings.OBContinueButton, style: .default) { [weak self] _ in
          self?.handleLinkWithSafariViewController(url, tab: tab)
        }
      )

      alert.addAction(UIAlertAction(title: Strings.cancelButtonTitle, style: .cancel))
      present(alert, animated: true)

      download.cancel()
      return
    }

    let isVCard = MIMEType.isVCard(download.mimeType)
    if isVCard {
      // Never present contact UI for a tab the user isn't looking at
      guard tab === tabManager.selectedTab, let pageOrigin = tab.visibleURL?.origin else {
        download.cancel()
        return
      }
      tab.pendingVCardDownloadOrigin = pageOrigin
    }

    Task {
      let suggestedFilename = download.filename
      // Passbook files and vCards initiated by the top-level page are presented in native UI that
      // the user must interact with before anything is saved, so they don't require a prompt.
      // vCards initiated by any other frame (e.g. a cross-origin iframe) must be confirmed.
      let requiresPrompt =
        isVCard
        ? !isDownloadInitiatedByTopLevelPage(download, tab: tab)
        : ![MIMEType.passbook, MIMEType.passbookBundle].contains(download.mimeType)
      if requiresPrompt {
        let shouldDownload = await downloadAlert(
          for: download,
          tab: tab,
          suggestedFileName: suggestedFilename
        )
        if !shouldDownload {
          if isVCard {
            tab.pendingVCardDownloadOrigin = nil
          }
          return
        }
      }

      let url: URL
      do {
        // Each download is written to its own unique directory so that another download with the
        // same suggested file name can't replace its contents while it is in progress.
        url = try await Download.uniqueTemporaryDownloadPath(for: suggestedFilename)
      } catch {
        Logger.module.error("Failed to create temporary download directory: \(error)")
        if isVCard {
          tab.pendingVCardDownloadOrigin = nil
        }
        download.cancel()
        return
      }

      // FIXME: I dont think DownloadQueue even works atm
      downloadQueue.enqueue(download)

      download.startDownloadToLocalFileAtPath(url.path(percentEncoded: false))

      if #available(iOS 26.0, *) {
        downloadBackgroundTaskModel?.addDownload(download)
      }
    }
  }

  public func tab(_ tab: some TabState, didFinishDownload download: Download, error: (any Error)?) {
    if #available(iOS 26.0, *) {
      downloadBackgroundTaskModel?.removeDownload(download)
    }

    var vCardPageOrigin: URLOrigin?
    if MIMEType.isVCard(download.mimeType) {
      vCardPageOrigin = tab.pendingVCardDownloadOrigin
      tab.pendingVCardDownloadOrigin = nil
    }

    guard let destinationURL = download.destinationURL, error == nil else {
      downloadQueue.download(download, didCompleteWithError: error)

      if let destinationURL = download.destinationURL {
        Task {
          await Download.removeTemporaryDownloadDirectory(containing: destinationURL)
        }
      }

      if let error, (error as NSError).code == URLError.cancelled.rawValue {
        // If the download was cancelled then we can ignore the error
        return
      }

      // display an error
      let alertController = UIAlertController(
        title: Strings.unableToDownloadFileErrorTitle,
        message: Strings.unableToDownloadFileErrorMessage,
        preferredStyle: .alert
      )
      alertController.addAction(UIAlertAction(title: Strings.OKString, style: .cancel) { _ in })
      present(alertController, animated: true, completion: nil)

      return
    }

    if [MIMEType.passbook, MIMEType.passbookBundle].contains(download.mimeType) {
      downloadQueue.download(download, didFinishDownloadingTo: destinationURL)
      if let passbookHelper = OpenPassBookHelper(
        request: nil,
        mimeType: download.mimeType,
        passURL: download.destinationURL,
        canShowInWebView: false,
        forceDownload: false,
        browserViewController: self
      ) {
        _ = Task {
          await passbookHelper.open()
          await Download.removeTemporaryDownloadDirectory(containing: destinationURL)
        }
      }
      return
    }

    // Handle VCard files - display in contact modal instead of downloading to Files
    if MIMEType.isVCard(download.mimeType) {
      downloadQueue.download(download, didFinishDownloadingTo: destinationURL)

      // Only present the contact UI if the user is still viewing the same site that started the
      // download and nothing else is currently presented over the browser.
      guard let vCardPageOrigin,
        tab === tabManager.selectedTab,
        tab.isVisible,
        tab.visibleURL?.origin == vCardPageOrigin,
        presentedViewController == nil
      else {
        Task {
          await Download.removeTemporaryDownloadDirectory(containing: destinationURL)
        }
        return
      }

      Task {
        do {
          let vcardData = try Data(contentsOf: destinationURL)
          try vCardHelper.openVCard(from: vcardData)
        } catch {
          // If VCard parsing fails, show an error
          let alertController = UIAlertController(
            title: Strings.VCard.unableToOpenContactErrorTitle,
            message: Strings.VCard.unableToOpenContactErrorMessage,
            preferredStyle: .alert
          )
          alertController.addAction(UIAlertAction(title: Strings.OKString, style: .cancel) { _ in })
          present(alertController, animated: true, completion: nil)
        }
        await Download.removeTemporaryDownloadDirectory(containing: destinationURL)
      }
      return
    }

    let filename = download.filename
    Task {
      do {
        let destination = try await Download.uniqueDownloadPathForFilename(filename)
        try await AsyncFileManager.default.moveItem(at: destinationURL, to: destination)
        downloadQueue.download(download, didFinishDownloadingTo: destination)
      } catch {
        downloadQueue.download(download, didCompleteWithError: error)
      }
      await Download.removeTemporaryDownloadDirectory(containing: destinationURL)
    }
  }

  /// Whether or not the download was initiated by the top-level page displayed in the tab, as
  /// opposed to a subframe from another origin.
  private func isDownloadInitiatedByTopLevelPage(
    _ download: Download,
    tab: some TabState
  ) -> Bool {
    // The originating host is the security origin of the frame that initiated the download and is
    // only populated on iOS 18.2+, so if it is unavailable the download must be confirmed.
    guard let pageHost = tab.visibleURL?.host(percentEncoded: false),
      !download.originatingHost.isEmpty
    else {
      return false
    }
    return download.originatingHost.lowercased() == pageHost.lowercased()
  }

  // MARK: -

  /// Handles a link by opening it in an SFSafariViewController and presenting it on the BVC.
  ///
  /// This is unfortunately neccessary to handle certain downloads natively such as ics/calendar invites and
  /// mobileconfiguration files.
  ///
  /// The user unfortunately has to  dismiss it manually after they have handled the file.
  /// Chrome iOS does the same
  private func handleLinkWithSafariViewController(_ url: URL, tab: some TabState) {
    let vc = SFSafariViewController(url: url, configuration: .init())
    vc.modalPresentationStyle = .formSheet
    self.present(vc, animated: true)

    // If the website opened this URL in a separate tab, remove the empty tab
    if tab.visibleURL == nil || tab.visibleURL?.absoluteString == "about:blank" {
      tabManager.removeTab(tab)
    }
  }

  @MainActor
  private func downloadAlert(
    for download: Download,
    tab: some TabState,
    suggestedFileName: String
  ) async -> Bool {
    // Never present the download alert on a tab that isn't visible
    guard tab === tabManager.selectedTab
    else {
      return false
    }

    // Only show the origin displayed on the download alert on 18.2+
    var host = ""
    if #available(iOS 18.2, *) {
      // The originating host is only populated running on iOS 18.2.
      host = download.originatingHost
      // Use the originating host provided by WKWebView.
      if host.isEmpty, let redirectedURLHost = download.redirectedURL?.host {
        // If originating host is not available (e.g. the download is triggered
        // by a data:// frame, use the download host instead).
        host = redirectedURLHost
      }
    }

    // The following logic for the title is from Chromium: https://github.com/brave/brave-browser/issues/45988
    // Title has a max length of 33 characters and can be truncated in the middle to allow showing
    // the beginning of the file name as well as the extension.
    // Truncate the file-name after stripping any unicode control characters
    // Max file name length of 33 characters (same as Chromium)
    let filename = suggestedFileName
      .sanitizedAndPercentEncoded
      .truncatingMiddle(maxLength: 33)

    let totalBytesExpected = download.totalBytesExpected

    let expectedSize =
      totalBytesExpected != nil
      ? ByteCountFormatter.string(fromByteCount: totalBytesExpected!, countStyle: .file)
      : nil

    let title = host.isEmpty ? "\(filename)" : "\(filename) - \(host)"

    var downloadActionText = Strings.download
    if let expectedSize = expectedSize {
      downloadActionText += " (\(expectedSize))"
    }

    return await withCheckedContinuation { continuation in
      let downloadAlert = UIAlertController(
        title: title,
        message: nil,
        preferredStyle: .actionSheet
      )

      downloadAlert.addAction(
        UIAlertAction(title: downloadActionText, style: .default) { _ in
          continuation.resume(returning: true)
        }
      )

      downloadAlert.addAction(
        UIAlertAction(title: Strings.cancelButtonTitle, style: .cancel) { _ in
          continuation.resume(returning: false)
        }
      )

      downloadAlert.popoverPresentationController?.do {
        $0.sourceView = view
        $0.sourceRect = CGRect(x: view.bounds.midX, y: view.bounds.maxY - 16, width: 0, height: 0)
        $0.permittedArrowDirections = []
      }

      present(downloadAlert, animated: true, completion: nil)
    }
  }
}
