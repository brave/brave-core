// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveShared
import Shared
import XCTest

@testable import Brave

class WalletRedirectHandlerTests: XCTestCase {
  private let explorer = URL(string: "https://etherscan.io/tx/0x1?a=1&b=%2F#frag")!

  private let nonWebURLs = [
    "javascript:alert(1)",
    "data:text/html,hi",
    "brave://wallet/crypto",
    "internal://local/about/home",
    "about:blank",
  ]

  private func firstCapture(of pattern: String, in string: String) throws -> String? {
    let regex = try NSRegularExpression(pattern: pattern)
    let range = NSRange(string.startIndex..., in: string)
    guard let match = regex.firstMatch(in: string, range: range),
      let captured = Range(match.range(at: 1), in: string)
    else {
      return nil
    }
    return String(string[captured])
  }

  func testRedirectURLRoundTripsTarget() throws {
    let redirect = try XCTUnwrap(WalletRedirectHandler.redirectURL(for: explorer))
    let internalURL = try XCTUnwrap(InternalURL(redirect))
    XCTAssertTrue(internalURL.isWalletRedirectPage)
    XCTAssertEqual(internalURL.extractedUrlParam, explorer)
    // The URL bar shows the explorer, not the internal page.
    XCTAssertEqual(internalURL.displayURL, explorer)
    XCTAssertEqual(redirect.displayURL, explorer)
  }

  func testRedirectURLRejectsNonWebTargets() throws {
    for spec in nonWebURLs {
      let url = try XCTUnwrap(URL(string: spec))
      XCTAssertNil(WalletRedirectHandler.redirectURL(for: url), spec)
      XCTAssertNil(walletBlockExplorerRequest(for: url), spec)
    }
  }

  // Only a privileged request is served by the internal scheme handler.
  func testRequestIsPrivilegedRedirect() throws {
    let request = try XCTUnwrap(walletBlockExplorerRequest(for: explorer))
    let url = try XCTUnwrap(request.url)
    XCTAssertTrue(request.isPrivileged)
    XCTAssertTrue(try XCTUnwrap(InternalURL(url)).isAuthorized)
    XCTAssertEqual(InternalURL(url)?.extractedUrlParam, explorer)
  }

  func testHTMLReplacesLocationWithTarget() throws {
    let html = try XCTUnwrap(WalletRedirectHandler.html(for: explorer))
    XCTAssertTrue(html.contains("location.replace("))
    XCTAssertTrue(html.contains("https:\\/\\/etherscan.io\\/tx\\/0x1?a=1&b=%2F#frag"))
    XCTAssertTrue(html.contains("<meta name=\"referrer\" content=\"no-referrer\">"))
    XCTAssertTrue(html.contains("default-src 'none'"))
  }

  // A mismatch would make CSP block the redirect script.
  func testHTMLScriptNonceMatchesCSP() throws {
    let html = try XCTUnwrap(WalletRedirectHandler.html(for: explorer))
    let cspNonce = try XCTUnwrap(firstCapture(of: "'nonce-([^']+)'", in: html))
    let scriptNonce = try XCTUnwrap(firstCapture(of: "<script nonce=\"([^\"]+)\">", in: html))
    XCTAssertFalse(cspNonce.isEmpty)
    XCTAssertEqual(cspNonce, scriptNonce)
  }

  func testHTMLHasSingleScriptElement() throws {
    let hostile = try XCTUnwrap(URL(string: "https://a.test/%3C%2Fscript%3E%22x"))
    let html = try XCTUnwrap(WalletRedirectHandler.html(for: hostile))
    XCTAssertEqual(html.components(separatedBy: "</script>").count, 2)
    XCTAssertEqual(html.components(separatedBy: "<script").count, 2)
  }

  func testHTMLRejectsNonWebTargets() throws {
    for spec in nonWebURLs {
      let url = try XCTUnwrap(URL(string: spec))
      XCTAssertNil(WalletRedirectHandler.html(for: url), spec)
    }
  }

  func testResponseServesRedirectPage() async throws {
    let redirect = try XCTUnwrap(WalletRedirectHandler.redirectURL(for: explorer))
    let result = await WalletRedirectHandler().response(forRequest: URLRequest(url: redirect))
    let (response, data) = try XCTUnwrap(result)
    XCTAssertEqual(response.mimeType, "text/html")
    XCTAssertTrue(try XCTUnwrap(String(data: data, encoding: .utf8)).contains("location.replace("))
  }

  func testResponseRejectsNonWebTarget() async throws {
    let url = try XCTUnwrap(
      URL(string: "\(InternalURL.baseUrl)/\(WalletRedirectHandler.path)?url=javascript%3Aalert(1)")
    )
    let result = await WalletRedirectHandler().response(forRequest: URLRequest(url: url))
    XCTAssertNil(result)
  }

  func testResponseRejectsMissingTarget() async throws {
    let url = try XCTUnwrap(URL(string: "\(InternalURL.baseUrl)/\(WalletRedirectHandler.path)"))
    let result = await WalletRedirectHandler().response(forRequest: URLRequest(url: url))
    XCTAssertNil(result)
  }
}
