// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import Data
import Foundation

/// Saved tab groups for the sync service.
///
/// The factory takes the object installed before the profile loads and does not look again.
public final class TabGroupSyncSavedModel: NSObject, TabGroupSyncLocalModel {
  public static let shared = TabGroupSyncSavedModel()

  private var pauseCount = 0

  public func localGroupIDs() -> [UUID] {
    SessionTabGroup.groupIDsInDisplayOrder()
  }

  public func title(forGroupID groupID: UUID) -> String {
    SessionTabGroup.savedSyncState(groupId: groupID)?.title ?? ""
  }

  public func color(forGroupID groupID: UUID) -> Int16 {
    SessionTabGroup.savedSyncState(groupId: groupID)?.color ?? 0
  }

  public func isCollapsed(forGroupID groupID: UUID) -> Bool {
    SessionTabGroup.savedSyncState(groupId: groupID)?.collapsed ?? false
  }

  public func syncTabIDs(forGroupID groupID: UUID) -> [NSNumber] {
    (SessionTabGroup.savedSyncState(groupId: groupID)?.tabs ?? [])
      .map { NSNumber(value: $0.syncTabID) }
  }

  public func title(forSyncTabID syncTabID: Int32) -> String {
    SessionTab.savedSyncFields(syncTabId: syncTabID)?.title ?? ""
  }

  public func url(forSyncTabID syncTabID: Int32) -> URL? {
    SessionTab.savedSyncFields(syncTabId: syncTabID)?.url
  }

  public func selectedSyncTabIDs() -> [NSNumber] {
    SessionTab.selectedSyncTabIDs().map { NSNumber(value: $0) }
  }

  public func setLocalObservationPaused(_ paused: Bool) {
    if paused {
      pauseCount += 1
    } else {
      pauseCount = max(0, pauseCount - 1)
    }
  }

  public func isLocalObservationPaused() -> Bool {
    pauseCount > 0
  }

  public func createRemoteGroup(
    title: String,
    color: Int16,
    tabs: [TabGroupSyncRemoteTab]
  ) -> UUID? {
    onMain {
      TabManager.tabManagerForRemoteGroup()?.openRemoteGroup(
        title: title,
        color: color,
        tabs: tabs
      )
    }
  }

  public func updateRemoteGroup(
    groupID: UUID,
    title: String,
    color: Int16,
    tabs: [TabGroupSyncRemoteTab]
  ) {
    onMain {
      TabManager.tabManager(containing: groupID)?.updateRemoteGroup(
        groupID: groupID,
        title: title,
        color: color,
        tabs: tabs
      )
    }
  }

  public func closeRemoteGroup(groupID: UUID, ungroup: Bool) {
    onMain {
      TabManager.tabManager(containing: groupID)?.closeRemoteGroup(
        groupID: groupID,
        ungroup: ungroup
      )
    }
  }

  private func onMain<T>(_ work: @MainActor () -> T) -> T {
    if Thread.isMainThread {
      return MainActor.assumeIsolated(work)
    }
    return DispatchQueue.main.sync {
      MainActor.assumeIsolated(work)
    }
  }
}
