// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveShared
import Foundation

public protocol DownloadDelegate: AnyObject {
  func download(_ download: Download, didCompleteWithError error: Error?)
  func downloadDidUpgradeProgress(_ download: Download)
  func download(_ download: Download, didFinishDownloadingTo location: URL)
}

open class Download: NSObject {
  public weak var delegate: DownloadDelegate?

  public internal(set) var filename: String
  public internal(set) var mimeType: String
  public internal(set) var originalURL: URL?
  public internal(set) var redirectedURL: URL?
  public internal(set) var originatingHost: String
  public internal(set) var destinationURL: URL?

  public internal(set) var isStarted: Bool = false
  public internal(set) var isComplete = false

  public internal(set) var totalBytesExpected: Int64?
  public internal(set) var bytesDownloaded: Int64

  init(
    suggestedFilename: String,
    originalURL: URL?,
    redirectedURL: URL?,
    originatingHost: String,
    mimeType: String? = nil
  ) {

    // Strip out Unicode Bidi Control characters for RLO — Right-to-Left Override & LRO overrides
    self.filename = String(
      suggestedFilename.unicodeScalars.filter {
        !$0.properties.isBidiControl
      }.map(Character.init)
    )

    self.originalURL = originalURL
    self.redirectedURL = redirectedURL
    self.originatingHost = originatingHost
    self.mimeType = mimeType ?? "application/octet-stream"

    self.bytesDownloaded = 0

    super.init()
  }

  public func startDownloadToLocalFileAtPath(_ path: String) {
    if isStarted {
      return
    }
    isStarted = true
    let destination = URL(fileURLWithPath: path)
    self.destinationURL = destination
  }
  public func cancel() {}
  public func pause() {}
  public func resume() {}

  /// The root directory that in-progress downloads are written to before being moved to their
  /// final location.
  static var temporaryDownloadsDirectory: URL {
    FileManager.default.temporaryDirectory.appending(
      component: "Downloads",
      directoryHint: .isDirectory
    )
  }

  /// Creates a new uniquely named directory inside of the temporary downloads directory and
  /// returns a path inside of it to write a download named `filename` to.
  ///
  /// Each download must be written to its own location so that concurrent downloads sharing the
  /// same suggested file name cannot replace each other's contents.
  public static func uniqueTemporaryDownloadPath(for filename: String) async throws -> URL {
    let directory = temporaryDownloadsDirectory.appending(
      component: UUID().uuidString,
      directoryHint: .isDirectory
    )
    try await AsyncFileManager.default.createDirectory(
      at: directory,
      withIntermediateDirectories: true
    )
    // Path separators are replaced to ensure the file is always written directly inside of the
    // unique directory
    var sanitizedFilename = filename.replacing("/", with: "_")
    if sanitizedFilename.isEmpty || sanitizedFilename == "." || sanitizedFilename == ".." {
      sanitizedFilename = "download"
    }
    return directory.appending(component: sanitizedFilename, directoryHint: .notDirectory)
  }

  /// Removes the unique temporary directory created by `uniqueTemporaryDownloadPath(for:)` that
  /// contains `url`. Does nothing if `url` is not located in a temporary download directory.
  public static func removeTemporaryDownloadDirectory(containing url: URL) async {
    let directory = url.deletingLastPathComponent()
    guard
      directory.deletingLastPathComponent().standardizedFileURL.path
        == temporaryDownloadsDirectory.standardizedFileURL.path
    else {
      return
    }
    try? await AsyncFileManager.default.removeItem(at: directory)
  }

  public static func uniqueDownloadPathForFilename(_ filename: String) async throws -> URL {
    let downloadsPath = try await AsyncFileManager.default.downloadsPath()
    let basePath = downloadsPath.appending(path: filename)
    let fileExtension = basePath.pathExtension
    let filenameWithoutExtension =
      !fileExtension.isEmpty ? String(filename.dropLast(fileExtension.count + 1)) : filename

    var proposedPath = basePath
    var count = 0

    while await AsyncFileManager.default.fileExists(atPath: proposedPath.path) {
      count += 1

      let proposedFilenameWithoutExtension = "\(filenameWithoutExtension) (\(count))"
      proposedPath = downloadsPath.appending(path: proposedFilenameWithoutExtension)
        .appendingPathExtension(fileExtension)
    }

    return proposedPath
  }
}
