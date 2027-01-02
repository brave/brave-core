// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import XCTest

@testable import Web

class DownloadTests: XCTestCase {
  private func makeDownload(
    maxBytes: Int64?,
    totalBytesExpected: Int64?,
    bytesDownloaded: Int64
  ) -> Download {
    let download = Download(
      suggestedFilename: "",
      originalURL: nil,
      redirectedURL: nil,
      originatingHost: ""
    )
    download.maxBytes = maxBytes
    download.totalBytesExpected = totalBytesExpected
    download.bytesDownloaded = bytesDownloaded
    return download
  }

  func testExceedsMaxBytes_withoutLimit_isFalse() {
    let download = makeDownload(
      maxBytes: nil,
      totalBytesExpected: Int64.max,
      bytesDownloaded: Int64.max
    )
    XCTAssertFalse(download.exceedsMaxBytes)
  }

  func testExceedsMaxBytes_atLimit_isFalse() {
    let download = makeDownload(maxBytes: 10, totalBytesExpected: 10, bytesDownloaded: 10)
    XCTAssertFalse(download.exceedsMaxBytes)
  }

  func testExceedsMaxBytes_whenExpectedTotalIsOverLimit_isTrue() {
    let download = makeDownload(maxBytes: 10, totalBytesExpected: 11, bytesDownloaded: 0)
    XCTAssertTrue(download.exceedsMaxBytes)
  }

  func testExceedsMaxBytes_whenReceivedIsOverLimit_isTrue() {
    // A server can under-report, or not report, the size it then sends.
    let download = makeDownload(maxBytes: 10, totalBytesExpected: 5, bytesDownloaded: 11)
    XCTAssertTrue(download.exceedsMaxBytes)
  }

  func testExceedsMaxBytes_whenTotalIsUnknown_isFalseUntilReceivedIsOverLimit() {
    // Chromium reports an unknown total size as -1.
    let download = makeDownload(maxBytes: 10, totalBytesExpected: -1, bytesDownloaded: 10)
    XCTAssertFalse(download.exceedsMaxBytes)

    download.bytesDownloaded = 11
    XCTAssertTrue(download.exceedsMaxBytes)
  }
}
