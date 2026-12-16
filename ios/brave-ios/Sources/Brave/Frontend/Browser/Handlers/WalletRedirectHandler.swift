// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Foundation
import Shared

/// Serves `internal://local/wallet-redirect?url=<explorer>`, a page that
/// immediately replaces itself with the explorer URL.
///
/// Wallet opens are native, so a plain `loadRequest` has no initiator and
/// WebKit treats it as same-site, sending SameSite=Strict cookies. Here the
/// explorer load is started by this internal document, so WebKit treats it as
/// cross-site: Lax cookies are sent and Strict cookies are withheld.
public class WalletRedirectHandler: InternalSchemeResponse {
  public static let path = InternalURL.Path.walletRedirect.rawValue

  public init() {}

  /// The internal URL that redirects to `target`, or nil if `target` is not
  /// http(s). Load it with `PrivilegedRequest` so the scheme handler serves it.
  public static func redirectURL(for target: URL) -> URL? {
    guard target.isWebPage(includeDataURIs: false),
      let encoded = target.absoluteString.addingPercentEncoding(
        withAllowedCharacters: .alphanumerics
      )
    else {
      return nil
    }
    return URL(
      string:
        "\(InternalURL.baseUrl)/\(path)?\(InternalURL.Param.url.rawValue)=\(encoded)"
    )
  }

  /// The redirect page for `target`, or nil if `target` is not http(s).
  static func html(for target: URL) -> String? {
    guard target.isWebPage(includeDataURIs: false),
      let json = try? JSONEncoder().encode(target.absoluteString),
      var literal = String(data: json, encoding: .utf8)
    else {
      return nil
    }
    // JSONEncoder escapes "/", so "</script>" cannot close the element. Also
    // escape "<" so no HTML-like sequence can appear inside the script.
    literal = literal.replacingOccurrences(of: "<", with: "\\u003C")
    let nonce = UUID().uuidString
    return """
      <!DOCTYPE html>
      <html>
      <head>
      <meta charset="utf-8">
      <meta name="referrer" content="no-referrer">
      <meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'nonce-\(nonce)'">
      <script nonce="\(nonce)">location.replace(\(literal));</script>
      </head>
      <body></body>
      </html>
      """
  }

  public func response(forRequest request: URLRequest) async -> (URLResponse, Data)? {
    guard let url = request.url, let internalURL = InternalURL(url),
      internalURL.isWalletRedirectPage,
      let target = internalURL.extractedUrlParam,
      let html = Self.html(for: target)
    else {
      return nil
    }
    return (InternalSchemeHandler.response(forUrl: internalURL.url), Data(html.utf8))
  }
}
