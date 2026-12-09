// Copyright 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import CoreData
import Foundation
import UIKit
import os.log

public final class SessionTab: NSManagedObject, CRUD {
  @NSManaged public var index: Int32
  @NSManaged public var interactionState: Data
  @NSManaged private(set) public var isPrivate: Bool
  @NSManaged private(set) public var isSelected: Bool
  @NSManaged public var lastUpdated: Date
  @NSManaged public var screenshotData: Data
  @NSManaged public internal(set) var syncTabId: Int32
  @NSManaged public var title: String
  @NSManaged public var url: URL?
  @NSManaged private(set) public var tabId: UUID

  @NSManaged internal(set) public var sessionTabGroup: SessionTabGroup?
  @NSManaged private(set) public var sessionWindow: SessionWindow?

  @available(*, unavailable)
  public init() {
    fatalError("No Such Initializer: init()")
  }

  @available(*, unavailable)
  public init(context: NSManagedObjectContext) {
    fatalError("No Such Initializer: init(context:)")
  }

  @objc
  private override init(entity: NSEntityDescription, insertInto context: NSManagedObjectContext?) {
    super.init(entity: entity, insertInto: context)
  }

  public init(
    context: NSManagedObjectContext,
    sessionWindow: SessionWindow,
    sessionTabGroup: SessionTabGroup?,
    index: Int32,
    interactionState: Data,
    isPrivate: Bool,
    isSelected: Bool,
    lastUpdated: Date,
    screenshotData: Data,
    title: String,
    url: URL?,
    tabId: UUID = UUID(),
    syncTabId: Int32
  ) {
    guard let entity = Self.entity(context) else {
      fatalError("No such Entity: SessionTab")
    }

    if let sessionTabGroup = sessionTabGroup,
      sessionTabGroup.sessionWindow?.windowId != sessionWindow.windowId
    {
      fatalError(
        "Cannot add a tab to a different window and group. The group must belong to the same window as the tab"
      )
    }

    super.init(entity: entity, insertInto: context)
    self.sessionWindow = sessionWindow
    self.sessionTabGroup = sessionTabGroup
    self.index = index
    self.interactionState = interactionState
    self.isPrivate = isPrivate
    self.isSelected = isSelected
    self.lastUpdated = lastUpdated
    self.screenshotData = screenshotData
    self.title = title
    self.url = url
    self.tabId = tabId
    self.syncTabId = syncTabId
  }
}

// MARK: - Public

extension SessionTab {
  public var screenshot: UIImage? {
    get {
      return screenshotData.isEmpty ? nil : UIImage(data: screenshotData)
    }

    set {
      self.screenshotData = newValue?.jpegData(compressionQuality: 0.3) ?? Data()
    }
  }

  public static func exists(tabId: UUID) -> Bool {
    return Self.exists(tabId: tabId, in: DataController.viewContext)
  }

  public static func exists(tabId: UUID, in context: NSManagedObjectContext) -> Bool {
    let predicate = NSPredicate(
      format: "\(#keyPath(SessionTab.tabId)) == %@",
      argumentArray: [tabId]
    )
    return Self.count(predicate: predicate, context: context) != 0
  }

  /// Returns the tab with the specificed tabId
  public static func from(tabId: UUID) -> SessionTab? {
    return Self.from(tabId: tabId, in: DataController.viewContext)
  }

  /// Title and URL of the regular tab with this sync id. Nil when the id is `0` or unknown.
  public static func savedSyncFields(syncTabId: Int32) -> (title: String, url: URL?)? {
    guard syncTabId > 0 else { return nil }
    return DataController.read { context in
      guard
        let tab = first(
          where: NSPredicate(format: "syncTabId == %d AND isPrivate == NO", syncTabId),
          context: context
        )
      else { return nil }
      return (tab.title, tab.url)
    }
  }

  /// Sync ids of the selected regular tabs. `0` is omitted.
  public static func selectedSyncTabIDs() -> [Int32] {
    DataController.read { context in
      let tabs =
        all(
          where: NSPredicate(format: "isSelected == YES AND isPrivate == NO AND syncTabId > 0"),
          context: context
        ) ?? []
      return tabs.map(\.syncTabId)
    }
  }

  public static func all() -> [SessionTab] {
    let sortDescriptors = [NSSortDescriptor(key: #keyPath(SessionTab.index), ascending: true)]
    return all(sortDescriptors: sortDescriptors) ?? []
  }

  public static func all(noOlderThan timeInterval: TimeInterval) -> [SessionTab] {
    let lastUpdatedKeyPath = #keyPath(SessionTab.lastUpdated)
    let date = Date().advanced(by: -timeInterval) as NSDate

    let sortDescriptors = [NSSortDescriptor(key: #keyPath(SessionTab.index), ascending: true)]
    let predicate = NSPredicate(
      format: "\(lastUpdatedKeyPath) = nil OR \(lastUpdatedKeyPath) > %@",
      date
    )
    return all(where: predicate, sortDescriptors: sortDescriptors) ?? []
  }

  /// Returns the URLs of the persisted tabs belonging to the given windows
  public static func allURLs(isPrivate: Bool, inWindows windowIds: [UUID]) -> [URL] {
    return all(where: predicate(isPrivate: isPrivate, inWindows: windowIds))?.compactMap { $0.url }
      ?? []
  }

  public static func delete(tabId: UUID) {
    DataController.perform { context in
      guard let sessionTab = SessionTab.from(tabId: tabId, in: context) else {
        return
      }

      sessionTab.delete(context: .existing(context))
    }
  }

  public static func deleteAll() {
    deleteAll(context: .new(inMemory: false))
  }

  public static func deleteAll(tabIds: [UUID]) {
    let predicate = NSPredicate(format: "\(#keyPath(SessionTab.tabId)) IN %@", tabIds)
    deleteAll(predicate: predicate, context: .new(inMemory: false))
  }

  /// Deletes the persisted tabs belonging to the given windows whose URL matches `shouldDelete`
  public static func deleteAll(
    isPrivate: Bool,
    inWindows windowIds: [UUID],
    where shouldDelete: (URL) -> Bool
  ) {
    let tabIdKeyPath = #keyPath(SessionTab.tabId)
    let urlKeyPath = #keyPath(SessionTab.url)
    let request = NSFetchRequest<NSDictionary>(entityName: "SessionTab")
    request.resultType = .dictionaryResultType
    request.propertiesToFetch = [tabIdKeyPath, urlKeyPath]
    request.predicate = predicate(isPrivate: isPrivate, inWindows: windowIds)
    let results = (try? DataController.viewContext.fetch(request)) ?? []
    let tabIds = results.compactMap { result -> UUID? in
      guard let url = result[urlKeyPath] as? URL, shouldDelete(url) else { return nil }
      return result[tabIdKeyPath] as? UUID
    }
    guard !tabIds.isEmpty else { return }
    deleteAll(tabIds: tabIds)
  }

  public static func deleteAll(olderThan timeInterval: TimeInterval) {
    let lastUpdatedKeyPath = #keyPath(SessionTab.lastUpdated)
    let date = Date().advanced(by: -timeInterval) as NSDate
    let predicate = NSPredicate(
      format: "\(lastUpdatedKeyPath) != nil AND \(lastUpdatedKeyPath) < %@",
      date
    )
    self.deleteAll(predicate: predicate)
  }

  /// Marks the specified tab as selected
  /// Since only one tab can be active at a time, all other tabs are marked as deselected
  public static func setSelected(tabId: UUID) {
    DataController.perform { context in
      guard let tab = Self.from(tabId: tabId, in: context) else { return }

      let predicate = NSPredicate(format: "isSelected == true")
      all(where: predicate, context: context)?.forEach {
        $0.isSelected = false
      }

      tab.isSelected = true
    }
  }

  public static func touch(tabId: UUID) {
    DataController.perform { context in
      Self.from(tabId: tabId, in: context)?.lastUpdated = .now
    }
  }

  public static func update(tabId: UUID, interactionState: Data, title: String, url: URL) {
    DataController.perform { context in
      guard let sessionTab = Self.from(tabId: tabId, in: context) else {
        Logger.module.error("Error: SessionTab.update missing managed object")
        return
      }
      sessionTab.interactionState = interactionState
      sessionTab.title = title
      sessionTab.url = url
      sessionTab.lastUpdated = .now
    }
  }

  public static func updateScreenshot(tabId: UUID, screenshot: UIImage?) {
    DataController.perform { context in
      guard let sessionTab = Self.from(tabId: tabId, in: context) else { return }
      sessionTab.screenshot = screenshot
    }
  }

  public static func saveTabOrder(tabIds: [UUID]) {
    DataController.perform { context in
      for (index, tabId) in tabIds.enumerated() {
        guard let tab = Self.from(tabId: tabId, in: context) else {
          Logger.module.error("Error: SessionTab.updateScreenshot missing managed object")
          continue
        }
        tab.index = Int32(index)
      }
    }
  }

  public static func updateAll(
    synchronously: Bool,
    tabs: [(tabId: UUID, interactionState: Data, title: String, url: URL)]
  ) {
    DataController.perform(
      context: synchronously ? .existing(DataController.viewContext) : .new(inMemory: false)
    ) { context in
      for tab in tabs {
        guard let sessionTab = Self.from(tabId: tab.tabId, in: context) else {
          Logger.module.error("Error: SessionTab.updateAll missing managed object")
          continue
        }
        sessionTab.interactionState = tab.interactionState
        sessionTab.title = tab.title
        sessionTab.url = tab.url
      }
      if synchronously {
        try? context.save()
      }
    }
  }

  public static func purgeSessionData() {
    DataController.performOnMainContext { context in
      for tab in Self.all() {
        tab.interactionState = Data()
      }

      do {
        try context.save()
      } catch {
        Logger.module.error("Error: SessionTabs not saved!")
      }
    }
  }

  public static func createIfNeeded(
    windowId: UUID,
    tabId: UUID,
    title: String,
    tabURL: URL,
    isPrivate: Bool,
    syncTabId: Int32
  ) {
    // A regular tab's id is a WebStateID, which is never 0. Private tabs are not synced.
    guard isPrivate || syncTabId > 0 else { return }

    DataController.perform { context in
      guard !SessionTab.exists(tabId: tabId, in: context),
        let window = SessionWindow.from(windowId: windowId, in: context)
      else { return }

      _ = SessionTab(
        context: context,
        sessionWindow: window,
        sessionTabGroup: nil,
        index: Int32(window.sessionTabs?.count ?? 0),
        interactionState: Data(),
        isPrivate: isPrivate,
        isSelected: false,
        lastUpdated: .now,
        screenshotData: Data(),
        title: title,
        url: tabURL,
        tabId: tabId,
        syncTabId: syncTabId
      )

      do {
        try context.save()
      } catch {
        Logger.module.error(
          "performTask save error: \(error.localizedDescription, privacy: .public)"
        )
      }
    }
  }

  /// Writes a sync id onto regular tabs that still have none. An id already stored is left as it is.
  public static func assignSyncTabIds(_ idsByTabId: [UUID: Int32]) {
    DataController.perform { context in
      for (tabId, syncTabId) in idsByTabId {
        guard syncTabId > 0,
          let sessionTab = SessionTab.from(tabId: tabId, in: context),
          !sessionTab.isPrivate,
          sessionTab.syncTabId == 0
        else { continue }
        sessionTab.syncTabId = syncTabId
      }
    }
  }

  public static func move(tab tabId: UUID, toWindow windowId: UUID) {
    DataController.performOnMainContext { context in
      guard let tab = SessionTab.from(tabId: tabId, in: context),
        let window = SessionWindow.from(windowId: windowId, in: context)
      else {
        return
      }

      tab.sessionWindow = window
      // A group belongs to a single window, so a tab that moves to another one leaves its group.
      // A group left without tabs is removed by `SessionTabGroup.deleteAllEmpty()`.
      if let group = tab.sessionTabGroup, group.sessionWindow?.windowId != windowId {
        tab.sessionTabGroup = nil
      }

      do {
        try context.save()
      } catch {
        Logger.module.error(
          "performTask save error: \(error.localizedDescription, privacy: .public)"
        )
      }
    }
  }
}

// MARK: - Private

extension SessionTab {
  /// Matches the tabs with a URL belonging to the given windows
  private static func predicate(isPrivate: Bool, inWindows windowIds: [UUID]) -> NSPredicate {
    NSPredicate(
      format:
        "\(#keyPath(SessionTab.isPrivate)) == %@ AND \(#keyPath(SessionTab.url)) != nil AND \(#keyPath(SessionTab.sessionWindow)).windowId IN %@",
      NSNumber(value: isPrivate),
      windowIds
    )
  }

  static func from(tabId: UUID, in context: NSManagedObjectContext) -> SessionTab? {
    let predicate = NSPredicate(
      format: "\(#keyPath(SessionTab.tabId)) == %@",
      argumentArray: [tabId]
    )
    return first(where: predicate, context: context)
  }

  private static func entity(_ context: NSManagedObjectContext) -> NSEntityDescription? {
    return NSEntityDescription.entity(forEntityName: "SessionTab", in: context)
  }
}
