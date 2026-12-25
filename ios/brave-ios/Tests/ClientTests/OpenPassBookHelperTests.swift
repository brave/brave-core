// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import XCTest

@testable import Brave

class OpenPassBookHelperTests: XCTestCase {
  private var directory: URL!

  override func setUpWithError() throws {
    directory = FileManager.default.temporaryDirectory.appending(component: UUID().uuidString)
    try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
  }

  override func tearDownWithError() throws {
    try FileManager.default.removeItem(at: directory)
  }

  private func writeFile(size: Int) throws -> URL {
    let url = directory.appending(component: "pass.pkpass")
    try Data(count: size).write(to: url)
    return url
  }

  func testReadPassData_atLimit_returnsData() throws {
    let url = try writeFile(size: OpenPassBookHelper.maxPassBytes)
    let data = try OpenPassBookHelper.readPassData(at: url)
    XCTAssertEqual(data.count, OpenPassBookHelper.maxPassBytes)
  }

  func testReadPassData_overLimit_throwsFileReadTooLarge() throws {
    let url = try writeFile(size: OpenPassBookHelper.maxPassBytes + 1)
    XCTAssertThrowsError(try OpenPassBookHelper.readPassData(at: url)) { error in
      XCTAssertEqual((error as? CocoaError)?.code, .fileReadTooLarge)
    }
  }

  func testReadPassData_emptyFile_returnsEmptyData() throws {
    let url = try writeFile(size: 0)
    XCTAssertTrue(try OpenPassBookHelper.readPassData(at: url).isEmpty)
  }

  func testReadPassData_missingFile_throws() {
    let url = directory.appending(component: "missing.pkpass")
    XCTAssertThrowsError(try OpenPassBookHelper.readPassData(at: url))
  }
}
