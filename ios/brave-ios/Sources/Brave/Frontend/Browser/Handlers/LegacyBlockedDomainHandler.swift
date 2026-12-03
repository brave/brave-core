// Copyright 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveShared
import Foundation
import Shared

/// Redirects restored `internal://local/blocked` session entries to their original URL, which then
/// displays the domain block interstitial as an error page if the domain is still blocked.
@MainActor
public class LegacyBlockedDomainHandler: InternalSchemeResponse {
  public static let path = InternalURL.Path.blocked.rawValue

  public init() {}

  @MainActor
  public func response(forRequest request: URLRequest) async -> (URLResponse, Data)? {
    guard let url = request.url, let internalURL = InternalURL(url),
      let originalURL = internalURL.extractedUrlParam,
      ["http", "https"].contains(originalURL.scheme),
      let encodedURL = try? JSONEncoder().encode(originalURL.absoluteString),
      let jsURL = String(data: encodedURL, encoding: .utf8)?
        .replacingOccurrences(of: "</", with: "<\\/")
    else { return nil }

    let html = "<!DOCTYPE html><script>location.replace(\(jsURL));</script>"
    return (InternalSchemeHandler.response(forUrl: internalURL.url), Data(html.utf8))
  }
}
