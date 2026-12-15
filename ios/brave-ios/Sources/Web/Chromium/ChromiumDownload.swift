// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import Foundation

class ChromiumDownload: Download, CWVDownloadTaskDelegate {
  var downloadTask: CWVDownloadTask
  var didFinish: (ChromiumDownload, Error?) -> Void

  init(
    downloadTask: CWVDownloadTask,
    didFinish: @escaping (ChromiumDownload, Error?) -> Void
  ) {
    self.downloadTask = downloadTask
    self.didFinish = didFinish

    super.init(
      suggestedFilename: downloadTask.suggestedFileName,
      originalURL: downloadTask.originalURL,
      redirectedURL: downloadTask.redirectedURL,
      originatingHost: downloadTask.originatingHost,
      mimeType: downloadTask.mimeType
    )

    self.bytesDownloaded = downloadTask.receivedBytes
    self.totalBytesExpected = downloadTask.totalBytes

    downloadTask.delegate = self
  }

  override func startDownloadToLocalFileAtPath(_ path: String) {
    super.startDownloadToLocalFileAtPath(path)
    downloadTask.startDownloadToLocalFile(atPath: path)
  }

  override func cancel() {
    super.cancel()
    downloadTask.cancel()
  }

  override func resume() {
    guard let destinationURL else { return }
    downloadTask.startDownloadToLocalFile(atPath: destinationURL.path)
  }

  func downloadTask(_ downloadTask: CWVDownloadTask, didFinishWithError error: (any Error)?) {
    let error: (any Error)? = error.map { error in
      let chromeError = error as NSError
      if chromeError.code == CWVDownloadErrorAborted {
        // Swap the Chromium error with a standard cancelled URLError since TabState doesn't expose
        // Chromium specific types.
        return URLError(.cancelled)
      }
      return error
    }
    didFinish(self, error)
  }

  func downloadTaskProgressDidChange(_ downloadTask: CWVDownloadTask) {
    totalBytesExpected = downloadTask.totalBytes
    bytesDownloaded = downloadTask.receivedBytes
    // Not checked when starting, as cancelling there would finish the download before the caller
    // has finished setting it up.
    guard !exceedsMaxBytes else {
      cancel()
      return
    }
    delegate?.downloadDidUpgradeProgress(self)
  }
}
