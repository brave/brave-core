// Copyright 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import Foundation
import Shared

extension URL {
  /// Obtains a URLOrigin given the current URL
  ///
  /// Creates an Origin from |url|, as described at
  /// https://url.spec.whatwg.org/#origin, with the following additions:
  ///
  /// 1. If |url| is invalid or non-standard, an opaque Origin is constructed.
  /// 2. 'filesystem' URLs behave as 'blob' URLs (that is, the origin is parsed
  ///    out of everything in the URL which follows the scheme).
  /// 3. 'file' URLs all parse as ("file", "", 0).
  ///
  /// Note that the returned Origin may have a different scheme and host from
  /// |url| (e.g. in case of blob URLs - see OriginTest.ConstructFromGURL).
  public var origin: URLOrigin {
    .init(url: self)
  }

  public var isNewTabURL: Bool {
    // For now also include the prior legacy URL in the check
    if InternalURL.isValid(url: self) && path.contains("about/home") {
      return true
    }
    return scheme == "about" && host == "newtab"
  }

  /// Obtains a clean stripped url from the current Internal URL
  ///
  /// Returns the original url without  internal parameters
  public var strippedInternalURL: URL? {
    if let internalURL = InternalURL(self) {
      switch internalURL.urlType {
      case .web3Page:
        return internalURL.extractedUrlParam
      case .blockedPage:
        return decodeEmbeddedInternalURL(for: .blocked)
      case .httpBlockedPage:
        return decodeEmbeddedInternalURL(for: .httpBlocked)
      case .readerModePage:
        return decodeEmbeddedInternalURL(for: .readermode)
      default:
        return nil
      }
    }

    return nil
  }

  /// URL returned for display purposes
  public var displayURL: URL? {
    if self.absoluteString.starts(with: "blob:") {
      return self.havingRemovedAuthorisationComponents()
    }

    if self.isFileURL {
      return URL(string: "file://\(self.lastPathComponent)")
    }

    if self.isInternalURL(for: .readermode) {
      return self.decodeEmbeddedInternalURL(for: .readermode)?
        .havingRemovedAuthorisationComponents()
    }

    if let internalUrl = InternalURL(self),
      internalUrl.isWeb3URL || internalUrl.isHTTPBlockedPage
        || internalUrl.isBlockedPage || internalUrl.isWalletRedirectPage
    {
      return internalUrl.extractedUrlParam?.displayURL
    }

    if let internalUrl = InternalURL(self), internalUrl.isBasicAuthURL {
      return self
    }

    if !isNewTabURL, !InternalURL.isValid(url: self) {
      return self.havingRemovedAuthorisationComponents()
    }

    return nil
  }

  /// Returns true if this is an embedded url for the given `InternalURL.Path`
  public func isInternalURL(for internalPath: InternalURL.Path) -> Bool {
    let scheme = self.scheme
    let host = self.host
    let path = self.path
    return scheme == InternalURL.scheme && host == InternalURL.host
      && path == "/\(internalPath.rawValue)"
  }

  /// Extract an embedded url given by the `url` query param from an interna urll (i.e. `internal://local`)
  public func decodeEmbeddedInternalURL(for internalPath: InternalURL.Path) -> URL? {
    guard self.isInternalURL(for: internalPath) else { return nil }
    let components = URLComponents(url: self, resolvingAgainstBaseURL: false)
    let queryItem = components?.queryItems?.first(where: {
      $0.name == InternalURL.Param.url.rawValue
    })
    guard let value = queryItem?.value else { return nil }
    return URL(string: value)
  }

  /// Embed a url into an internal URL for the given path. The url will be placed in a `url` querey param
  public func encodeEmbeddedInternalURL(
    for path: InternalURL.Path,
    headers: [String: String]? = nil
  ) -> URL? {
    let baseURL = "\(InternalURL.baseUrl)/\(path.rawValue)"

    guard
      let encodedURL = absoluteString.addingPercentEncoding(withAllowedCharacters: .alphanumerics)
    else {
      return nil
    }

    if let headers = headers, !headers.isEmpty,
      let data = try? JSONSerialization.data(withJSONObject: headers),
      let encodedHeaders = data.base64EncodedString.addingPercentEncoding(
        withAllowedCharacters: .alphanumerics
      )
    {
      return URL(
        string:
          "\(baseURL)?\(InternalURL.Param.url.rawValue)=\(encodedURL)&headers=\(encodedHeaders)"
      )
    }

    return URL(string: "\(baseURL)?\(InternalURL.Param.url.rawValue)=\(encodedURL)")
  }

  /// Determines the predominant directionality of the URL's text as defined:
  /// - Left-To-Right - if a string has a strong LTR directionality, it would be laid out LTR.
  /// - Right-To-Left - if a string has a strong RTL directionality, it would be laid out RTL.
  /// - Mixed - if a string contains BOTH a strong LTR and RTL directionality
  /// - Neutral - if a string contains NEITHER a strong LTR or RTL directionality (empty string)
  /// Therefore, a string is `Uni-directional`, if it is LTR or RTL, but not both.
  public var isUnidirectional: Bool {
    // First format the URL which will decode the puny-coding
    var renderedString = URLFormatter.formatURL(
      absoluteString,
      formatTypes: [.omitDefaults, .omitTrivialSubdomains, .omitTrailingSlashOnBareHostname],
      unescapeOptions: .normal
    )

    // Strip scheme
    if let scheme,
      let range = renderedString.range(
        of: "^(\(scheme)://|\(scheme):)",
        options: .regularExpression
      )
    {
      renderedString.replaceSubrange(range, with: "")
    }

    return renderedString.bidiDirection != .mixed
  }

  /// Determines whether the URL would typically be rendered Left-To-Right instead of Right-To-Left
  public var isRenderedLeftToRight: Bool {
    // First format the URL which will decode the puny-coding
    var renderedString = URLFormatter.formatURL(
      absoluteString,
      formatTypes: [.omitDefaults, .omitTrivialSubdomains, .omitTrailingSlashOnBareHostname],
      unescapeOptions: .normal
    )

    // Strip scheme
    if let scheme,
      let range = renderedString.range(
        of: "^(\(scheme)://|\(scheme):)",
        options: .regularExpression
      )
    {
      renderedString.replaceSubrange(range, with: "")
    }

    return renderedString.bidiBaseDirection == .leftToRight
  }

  public var strippingBlobURLAuth: URL {
    guard self.scheme == "blob" else { return self }

    let blobURLString = self.absoluteString.dropFirst("blob:".count)

    guard let innerURL = URL(string: String(blobURLString)),
      var components = URLComponents(url: innerURL, resolvingAgainstBaseURL: true)
    else {
      return self
    }

    components.user = nil
    components.password = nil

    guard let cleanedInnerURL = components.url else {
      return self
    }

    return URL(string: "blob:\(cleanedInnerURL.absoluteString)") ?? self
  }

  /// Matches what `window.origin` would return in javascript.
  public var windowOriginURL: URL {
    var components = URLComponents()
    components.scheme = self.scheme
    components.port = self.port
    components.host = self.host
    return components.url ?? self
  }

  /// Returns the base domain from a given hostname unless URL is IPV6 or does not
  /// contain a `.`. The base domain name is defined as the public domain suffix
  /// with the base private domain attached to the front. For example, for the
  /// URL www.bbc.co.uk, the base domain would be bbc.co.uk. The base domain
  /// includes the public suffix (co.uk) + one level down (bbc).
  /// - returns The base domain string for the given host name.
  public var baseDomain: String? {
    guard !isIPv6, let host = host else { return nil }

    // If this is just a hostname and not a FQDN, use the entire hostname.
    if !host.contains(".") {
      return host
    }

    let registry = (self as NSURL).domainAndRegistry
    if !registry.isEmpty {
      return registry
    }

    // fallback to host if domainAndRegistry is empty
    return host
  }

  /// Returns the second level domain (SLD) of a url. It removes any subdomain/TLD
  ///
  /// E.g., https://m.foo.com/bar/baz?noo=abc#123  => foo
  public var hostSLD: String {
    guard let publicSuffix = self.publicSuffix, let baseDomain = self.baseDomain else {
      return self.normalizedHost() ?? self.absoluteString
    }
    return baseDomain.replacingOccurrences(of: ".\(publicSuffix)", with: "")
  }

  /// Checks if the URL is a YouTube URL.
  public var isYouTubeURL: Bool {
    guard let baseDomain else { return false }
    let youTubeDomains: Set<String> = ["youtube.com", "youtu.be"]
    return youTubeDomains.contains(baseDomain)
  }

  // Check if the website is supporting showing Add To playlist toast
  public var isPlaylistSupportedSiteURL: Bool {
    let urlHost = self.host ?? self.hostSLD

    var siteList = Set<String>([
      "youtube.com", "vimeo.com", "twitch.tv",
      "soundcloud.com", "dailymotion.com", "udemy.com",
      "floatplane.com", "newness.com", "ted.com",
      "pandora.tv", "watchnebula.com", "pbs.org",
      "curiositystream.com", "soccer-douga.com", "bitchute.com",
      "rumble.com", "gorf.tv", "odysee.com", "brighteon.com",
      "lbry.tv", "luminarypodcasts.com", "marthastewart.com",
      "bbcgoodfood.com", "bt.com", "skysports.com", "sky.co.nz",
      "kayosports.com.au", "listennotes.com", "vid.puffyan.us",
      "twitter.com", "x.com",
    ])

    /// Additional sites for Japanese locale
    if Locale.current.region?.identifier == "JP" {
      let japanList = Set<String>([
        "nicovideo.jp", "video.fc2.com", "musicpv.jp",
        "openrec.tv", "mirrativ.com", "mildom.com",
        "twitcasting.tv", "creators.yahoo.co.jp",
        "jp.voicetube.com", "openclassrooms.com",
        "udacity.com", "coursera.org", "edx.org",
        "3mcompany.jp", "eikoh-lms.com", "eikoh-http.akamaized.net",
        "asuka-academy.com", "chugakujuken.com", "ic0.tv",
        "aoi-zemi.com", "prog-8.com", "jmooc.jp", "schoo.jp",
        "nlp.netlearning.co.jp", "gacco.org", "dic.okedou.app",
        "okedou.app", "sports.yahoo.co.jp", "soccer.skyperfectv.co.jp",
      ])
      siteList.formUnion(japanList)
    }

    return siteList.contains(where: urlHost.contains)
  }

  public var isPlaylistBlockedSiteURL: Bool {
    let urlHost = self.host ?? self.hostSLD
    return urlHost == "talk.brave.com"
  }

  /// Returns true if we should show Shred option for the given URL.
  public var isShredAvailable: Bool {
    urlToShred != nil
  }

  /// The URL to shred. Extracts reader mode url if it's a reader
  /// mode internal url.
  public var urlToShred: URL? {
    if let internalURL = InternalURL(self) {
      if internalURL.isReaderModePage {
        return internalURL.extractedUrlParam
      }
      // only allow reader mode InternalURL to be shred
      return nil
    }
    guard scheme == "https" || scheme == "http" else {
      // Data is not stored for other schemes (`data`, `brave` / `chrome`, etc)
      return nil
    }
    return self
  }

  // Returns true if a string is a valid URL, with the specified optional scheme,
  // without percent encoding, idn encoding, or modifying the URL in any way.
  public static func isValidURLWithoutEncoding(text: String, scheme: String? = nil) -> Bool {
    guard let components = URLComponents(string: text) else {
      return false
    }

    // If a scheme was specified, check if it matches
    if let scheme = scheme, !scheme.isEmpty, components.scheme != scheme {
      return false
    }

    // A valid URL must have a non-empty host or path
    if (components.host ?? components.path).isEmpty {
      return false
    }

    return true
  }

  public static func uniqueFileName(_ filename: String, in folder: URL) async throws -> URL {
    let basePath = folder.appending(path: filename)
    let fileExtension = basePath.pathExtension
    let filenameWithoutExtension =
      !fileExtension.isEmpty ? String(filename.dropLast(fileExtension.count + 1)) : filename

    var proposedPath = basePath
    var count = 0

    while await AsyncFileManager.default.fileExists(atPath: proposedPath.path) {
      count += 1

      let proposedFilenameWithoutExtension = "\(filenameWithoutExtension) (\(count))"
      proposedPath = folder.appending(path: proposedFilenameWithoutExtension)
        .appending(path: fileExtension)
    }

    return proposedPath
  }

  /// Resolves the scheme of a URL, defaulting to `https` if none is present.
  ///
  /// This is useful when handling raw user input such as autofill form values, where the user
  /// may type `example.com` or `www.example.com` without a scheme.
  ///
  /// - Returns: The original URL unchanged if a scheme is already present,
  ///   otherwise a new URL with `https` prepended.
  ///
  /// - Note: This does not enforce a secure scheme — if the URL already has
  ///   `http` or any other scheme, it is left as-is.
  ///
  /// ## Examples
  /// ```
  /// URL(string: "brave.com")!.httpsIfSchemeless      // https://brave.com
  /// URL(string: "www.brave.com")!.httpsIfSchemeless  // https://www.brave.com
  /// URL(string: "https://brave.com")!.httpsIfSchemeless // https://brave.com
  /// URL(string: "http://brave.com")!.httpsIfSchemeless  // http://brave.com
  /// ```
  public var httpsIfSchemeless: URL {
    guard scheme == nil else { return self }
    let urlWithScheme = "https://" + absoluteString
    return URL(string: urlWithScheme) ?? self
  }

  /// Return true if url's scheme is either `chrome` or `brave` and host is `wallet`
  public var isWalletWebUIURL: Bool {
    ["chrome", "brave"].contains(scheme?.lowercased() ?? "") && host?.lowercased() == "wallet"
  }

  /// Return true if the url is a Brave application page: the new tab page or an `internal`,
  /// `brave` or `chrome` scheme url.
  ///
  /// Reader mode is excluded, since it displays the favicon of the page being read.
  public var isBraveApplicationURL: Bool {
    if isNewTabURL {
      return true
    }
    guard let scheme = scheme?.lowercased(),
      [InternalURL.scheme, "brave", "chrome"].contains(scheme)
    else { return false }
    return !isInternalURL(for: .readermode)
  }
}

extension InternalURL {

  enum URLType {
    case blockedPage
    case httpBlockedPage
    case readerModePage
    case web3Page
    case other
  }

  var urlType: URLType {
    // This needs to be before `isBlockedPage`
    // because http-blocked has the word "blocked" in it
    // We should refactor this code because its really iffy.
    if isHTTPBlockedPage {
      return .httpBlockedPage
    }

    if isBlockedPage {
      return .blockedPage
    }

    if isWeb3URL {
      return .web3Page
    }

    if isReaderModePage {
      return .readerModePage
    }

    return .other
  }
}
