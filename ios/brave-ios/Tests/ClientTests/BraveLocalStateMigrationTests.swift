// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShared
import Foundation
import Growth
import Preferences
import Web
import XCTest

@testable import Brave

private let deprecatedLastLaunchInfoPrefKey = "dau.last-launch-info"

private func utcTimestamp(year: Int, month: Int, day: Int) -> Int {
  let components = DateComponents(
    timeZone: TimeZone(identifier: "UTC")!,
    year: year,
    month: month,
    day: day
  )
  var calendar = Calendar(identifier: .gregorian)
  calendar.timeZone = TimeZone(identifier: "UTC")!
  return Int(calendar.date(from: components)!.timeIntervalSince1970)
}

class BraveLocalStateMigrationTests: XCTestCase {

  private var localState: FakePrefService!
  private var migration: BraveLocalStateMigration!

  override func setUp() {
    super.setUp()
    Preferences.defaultContainer.removeObject(
      forKey: deprecatedLastLaunchInfoPrefKey
    )
    Preferences.defaultContainer.removeObject(forKey: Preferences.DAU.firstPingParam.key)
    removeReferralPreferences()
    localState = FakePrefService()
    migration = BraveLocalStateMigration(localState: localState)
  }

  override func tearDown() {
    Preferences.defaultContainer.removeObject(
      forKey: deprecatedLastLaunchInfoPrefKey
    )
    Preferences.defaultContainer.removeObject(forKey: Preferences.DAU.firstPingParam.key)
    removeReferralPreferences()
    super.tearDown()
  }

  private func removeReferralPreferences() {
    Preferences.URP.referralCode.reset()
    Preferences.URP.referralCodeDeleteDate.reset()
    Preferences.URP.downloadId.reset()
    Preferences.URP.retryCountdown.reset()
    Preferences.URP.nextCheckDate.reset()
    Preferences.URP.referralLookupOutstanding.reset()
    Preferences.P3A.installationDate.reset()
    Preferences.DAU.installationDate.reset()
    Preferences.DAU.weekOfInstallation.reset()
    Preferences.Migration.referralsLocalStateCompleted.reset()
    Preferences.General.isFirstLaunch.reset()
  }

  // MARK: - migrateDAULastLaunchInfoPreference

  func testMigratingLastLaunchInfoWithValidTimestampSetsLastPingDate() {
    let timestamp = utcTimestamp(year: 2026, month: 1, day: 2)
    Preferences.defaultContainer.set(
      [timestamp, 1, 2, 1],
      forKey: deprecatedLastLaunchInfoPrefKey
    )

    migration.launchMigrations()

    XCTAssertEqual(localState.string(forPath: kLastCheckYMDPrefName), "2026-01-02")
  }

  func testMigratingLastLaunchInfoWithSingleElementArraySetsLastPingDate() {
    let timestamp = utcTimestamp(year: 2026, month: 1, day: 2)
    Preferences.defaultContainer.set(
      [timestamp],
      forKey: deprecatedLastLaunchInfoPrefKey
    )

    migration.launchMigrations()

    XCTAssertEqual(localState.string(forPath: kLastCheckYMDPrefName), "2026-01-02")
  }

  func testMigratingLastLaunchInfoWithEpochTimestampSetsEpochDate() {
    Preferences.defaultContainer.set(
      [0],
      forKey: deprecatedLastLaunchInfoPrefKey
    )

    migration.launchMigrations()

    XCTAssertEqual(localState.string(forPath: kLastCheckYMDPrefName), "1970-01-01")
  }

  func testMigratingLastLaunchInfoWithNonNilValueOverwritesFirstPingStatus() {
    Preferences.DAU.firstPingParam.value = true
    Preferences.defaultContainer.removeObject(forKey: Preferences.DAU.firstPingParam.key)
    Preferences.defaultContainer.set(
      [utcTimestamp(year: 2026, month: 1, day: 2)],
      forKey: deprecatedLastLaunchInfoPrefKey
    )

    migration.launchMigrations()

    XCTAssertFalse(Preferences.DAU.firstPingParam.value)
  }

  func testMigratingLastLaunchInfoWithNonNilValueClearsLegacyPreferenceKey() {
    Preferences.defaultContainer.set(
      [utcTimestamp(year: 2026, month: 1, day: 2)],
      forKey: deprecatedLastLaunchInfoPrefKey
    )

    migration.launchMigrations()

    XCTAssertNil(
      Preferences.defaultContainer.object(
        forKey: deprecatedLastLaunchInfoPrefKey
      )
    )
  }

  func testMigratingLastLaunchInfoWithEmptyArrayDoesNotSetLastPingDate() {
    Preferences.defaultContainer.set(
      [Int](),
      forKey: deprecatedLastLaunchInfoPrefKey
    )

    migration.launchMigrations()

    XCTAssertFalse(localState.hasPref(forPath: kLastCheckYMDPrefName))
  }

  func testMigratingLastLaunchInfoWithEmptyArrayDoesNotOverwriteFirstPingStatus() {
    Preferences.DAU.firstPingParam.value = true
    Preferences.defaultContainer.removeObject(forKey: Preferences.DAU.firstPingParam.key)
    Preferences.defaultContainer.set(
      [Int](),
      forKey: deprecatedLastLaunchInfoPrefKey
    )

    migration.launchMigrations()

    XCTAssertTrue(Preferences.DAU.firstPingParam.value)
  }

  func testMigratingLastLaunchInfoWithEmptyArrayClearsLegacyPreferenceKey() {
    Preferences.defaultContainer.set(
      [Int](),
      forKey: deprecatedLastLaunchInfoPrefKey
    )

    migration.launchMigrations()

    XCTAssertNil(
      Preferences.defaultContainer.object(
        forKey: deprecatedLastLaunchInfoPrefKey
      )
    )
  }

  func testMigratingLastLaunchInfoWithIncompatibleStoredTypeClearsLegacyKeyWithoutSideEffects() {
    Preferences.DAU.firstPingParam.value = true
    Preferences.defaultContainer.removeObject(forKey: Preferences.DAU.firstPingParam.key)
    Preferences.defaultContainer.set(
      "unexpected-string-value",
      forKey: deprecatedLastLaunchInfoPrefKey
    )

    migration.launchMigrations()

    XCTAssertNil(
      Preferences.defaultContainer.object(
        forKey: deprecatedLastLaunchInfoPrefKey
      )
    )
    XCTAssertFalse(localState.hasPref(forPath: kLastCheckYMDPrefName))
    XCTAssertTrue(Preferences.DAU.firstPingParam.value)
  }

  func testMigratingLastLaunchInfoWithNoLegacyPreferenceDoesNotSetLocalState() {
    migration.launchMigrations()

    XCTAssertFalse(localState.hasPref(forPath: kLastCheckYMDPrefName))
  }

  func testMigratingLastLaunchInfoWhenPingStatusAlreadyMigratedDoesNotOverwriteFistPingStatus() {
    Preferences.DAU.firstPingParam.value = true
    Preferences.defaultContainer.set(
      [utcTimestamp(year: 2026, month: 1, day: 2)],
      forKey: deprecatedLastLaunchInfoPrefKey
    )

    migration.launchMigrations()

    XCTAssertTrue(Preferences.DAU.firstPingParam.value)
  }

  func testMigratingLastLaunchInfoTwiceDoesNotOverwriteLastPingDate() {
    Preferences.defaultContainer.set(
      [utcTimestamp(year: 2026, month: 1, day: 2)],
      forKey: deprecatedLastLaunchInfoPrefKey
    )

    migration.launchMigrations()
    let ymdAfterFirstCall = localState.string(forPath: kLastCheckYMDPrefName)

    migration.launchMigrations()

    XCTAssertEqual(localState.string(forPath: kLastCheckYMDPrefName), ymdAfterFirstCall)
  }

  // MARK: - migrateReferralPreferences

  func testMigratingReferralCodeSetsPromoCode() {
    Preferences.URP.referralCode.value = "ASA1234"

    migration.launchMigrations()

    XCTAssertEqual(localState.string(forPath: kReferralPromoCodePrefName), "ASA1234")
    XCTAssertNil(Preferences.URP.referralCode.value)
  }

  func testMigratingReferralCodeBeforeDeleteDateSetsPromoCode() {
    Preferences.URP.referralCode.value = "ASA1234"
    Preferences.URP.referralCodeDeleteDate.value = Date().timeIntervalSince1970 + 1.days

    migration.launchMigrations()

    XCTAssertEqual(localState.string(forPath: kReferralPromoCodePrefName), "ASA1234")
    XCTAssertNil(Preferences.URP.referralCodeDeleteDate.value)
  }

  func testMigratingReferralCodeAfterDeleteDateDoesNotSetPromoCode() {
    Preferences.URP.referralCode.value = "ASA1234"
    Preferences.URP.referralCodeDeleteDate.value = Date().timeIntervalSince1970 - 1.days

    migration.launchMigrations()

    XCTAssertFalse(localState.hasPref(forPath: kReferralPromoCodePrefName))
    XCTAssertNil(Preferences.URP.referralCode.value)
    XCTAssertNil(Preferences.URP.referralCodeDeleteDate.value)
  }

  func testMigratingDownloadIdSetsDownloadId() {
    Preferences.URP.downloadId.value = "download-id"

    migration.launchMigrations()

    XCTAssertEqual(localState.string(forPath: kReferralDownloadIDPrefName), "download-id")
    XCTAssertNil(Preferences.URP.downloadId.value)
  }

  func testMigratingRetryCountdownSetsAttemptCount() {
    Preferences.URP.retryCountdown.value = 26

    migration.launchMigrations()

    XCTAssertEqual(localState.integer(forPath: kReferralAttemptCountPrefName), 4)
    XCTAssertNil(Preferences.URP.retryCountdown.value)
  }

  func testMigratingOutOfRangeRetryCountdownClampsAttemptCount() {
    Preferences.URP.retryCountdown.value = -5
    migration.launchMigrations()
    XCTAssertEqual(localState.integer(forPath: kReferralAttemptCountPrefName), 30)

    removeReferralPreferences()
    localState = FakePrefService()
    migration = BraveLocalStateMigration(localState: localState)

    Preferences.URP.retryCountdown.value = 45
    migration.launchMigrations()
    XCTAssertEqual(localState.integer(forPath: kReferralAttemptCountPrefName), 0)
  }

  func testMigratingNextCheckDateSetsAttemptTimestampOneDayEarlier() {
    let nextCheckDate = Date(timeIntervalSince1970: 1_800_000_000)
    Preferences.URP.nextCheckDate.value = nextCheckDate.timeIntervalSince1970

    migration.launchMigrations()

    XCTAssertEqual(
      localState.time(forPath: kReferralAttemptTimestampPrefName),
      nextCheckDate.addingTimeInterval(-1.days)
    )
    XCTAssertNil(Preferences.URP.nextCheckDate.value)
  }

  func testMigratingCompletedReferralLookupSetsInitialized() {
    Preferences.URP.referralLookupOutstanding.value = false

    migration.launchMigrations()

    XCTAssertTrue(localState.boolean(forPath: kReferralInitializationPrefName))
    XCTAssertNil(Preferences.URP.referralLookupOutstanding.value)
  }

  func testMigratingOutstandingReferralLookupDoesNotSetInitialized() {
    Preferences.URP.referralLookupOutstanding.value = true

    migration.launchMigrations()

    XCTAssertFalse(localState.hasPref(forPath: kReferralInitializationPrefName))
    XCTAssertNil(Preferences.URP.referralLookupOutstanding.value)
  }

  func testMigratingUpgradeWithoutReferralLookupSetsInitialized() {
    Preferences.General.isFirstLaunch.value = false

    migration.launchMigrations()

    XCTAssertTrue(localState.boolean(forPath: kReferralInitializationPrefName))
  }

  func testMigratingFirstLaunchWithoutReferralLookupDoesNotSetInitialized() {
    Preferences.General.isFirstLaunch.value = true

    migration.launchMigrations()

    XCTAssertFalse(localState.hasPref(forPath: kReferralInitializationPrefName))
  }

  func testMigratingReferralsSeedsFirstRunTimeFromP3AInstallationDate() {
    let p3aInstallationDate = Date(timeIntervalSince1970: 1_700_000_000)
    Preferences.P3A.installationDate.value = p3aInstallationDate
    Preferences.DAU.installationDate.value = Date(timeIntervalSince1970: 1_750_000_000)

    migration.launchMigrations()

    XCTAssertEqual(
      localState.time(forPath: kReferralFirstRunTimestampPrefName),
      p3aInstallationDate
    )
  }

  func testMigratingReferralsSeedsFirstRunTimeFromDAUInstallationDate() {
    let dauInstallationDate = Date(timeIntervalSince1970: 1_750_000_000)
    Preferences.DAU.installationDate.value = dauInstallationDate

    migration.launchMigrations()

    XCTAssertEqual(
      localState.time(forPath: kReferralFirstRunTimestampPrefName),
      dauInstallationDate
    )
  }

  func testMigratingReferralsWithoutInstallationDateDoesNotSetFirstRunTime() {
    migration.launchMigrations()

    XCTAssertFalse(localState.hasPref(forPath: kReferralFirstRunTimestampPrefName))
  }

  func testMigratingReferralsDoesNotOverwriteExistingFirstRunTime() {
    let existingFirstRunTime = Date(timeIntervalSince1970: 1_600_000_000)
    localState.set(existingFirstRunTime, forPath: kReferralFirstRunTimestampPrefName)
    Preferences.P3A.installationDate.value = Date(timeIntervalSince1970: 1_700_000_000)

    migration.launchMigrations()

    XCTAssertEqual(
      localState.time(forPath: kReferralFirstRunTimestampPrefName),
      existingFirstRunTime
    )
  }

  func testMigratingReferralsOnlyRunsOnce() {
    migration.launchMigrations()

    Preferences.URP.referralCode.value = "ASA1234"
    migration.launchMigrations()

    XCTAssertFalse(localState.hasPref(forPath: kReferralPromoCodePrefName))
    XCTAssertEqual(Preferences.URP.referralCode.value, "ASA1234")
  }
}
