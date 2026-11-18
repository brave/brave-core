// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShared
import BraveShields
import BraveWallet
import BraveWidgetsModels
import Data
import Foundation
import Growth
import Preferences
import Shared
import os.log

@MainActor
public class BraveProfileMigrations {
  let profileController: BraveProfileController
  public init(profileController: BraveProfileController) {
    self.profileController = profileController
  }

  public func launchMigrations() {
    migrateDeAmpPreferences()
    migrateDebouncePreferences()
    migrateDefaultUserAgentPreferences()
    migrateBlockPopupsPreferences()
    migrateSyncPasswordsDefault()
    // TODO(https://github.com/brave/brave-browser/issues/61088)
    // remove Shields migration code & CoreData attributes
    migrateShieldsToContentSettings()
    migrateYouTubeQualityPreference()
    migrateGPCPreference()
    migrateMediaBackgroundingPreference()
    migrateBlockAllCookiesPreference()
    migrateDefaultWalletPreferences()
    migrateTopSitesModePreference()
    migrateSponsoredAdsEnabledPreference()
    migrateHTTPSUpgradeLevelPreference()
    migrateShieldStatsPreferences()
    pruneWalletDAppsPermissions()
  }

  private func migrateDefaultUserAgentPreferences() {
    Preferences.DeprecatedPreferences.alwaysRequestDesktopSite.migrate { value in
      self.profileController.defaultHostContentSettings.defaultPageMode = value ? .desktop : .mobile
    }
  }

  private func migrateBlockPopupsPreferences() {
    Preferences.DeprecatedPreferences.blockPopups.migrate { value in
      self.profileController.defaultHostContentSettings.popupsAllowed = !value
    }
  }

  private func migrateDeAmpPreferences() {
    guard let isDeAmpEnabled = Preferences.Shields.autoRedirectAMPPagesDeprecated.value else {
      return
    }
    profileController.profile.prefs.set(isDeAmpEnabled, forPath: kDeAmpEnabled)
    Preferences.Shields.autoRedirectAMPPagesDeprecated.value = nil
  }

  private func migrateDebouncePreferences() {
    guard let isDebounceEnabled = Preferences.Shields.autoRedirectTrackingURLsDeprecated.value
    else {
      return
    }
    let debounceService = DebounceServiceFactory.get(profile: profileController.profile)
    debounceService?.isEnabled = isDebounceEnabled
    Preferences.Shields.autoRedirectTrackingURLsDeprecated.value = nil
  }

  @available(*, deprecated, message: "Use BraveShieldsTabHelper and/or content settings instead.")
  @MainActor public func migrateShieldsToContentSettings() {
    guard !Preferences.Shields.Migration.shieldsCoreDataToContentSettingsCompleted.value,
      let braveShieldsSettings = BraveShieldsSettingsServiceFactory.get(
        profile: profileController.profile
      )
    else {
      return
    }
    defer { Preferences.Shields.Migration.shieldsCoreDataToContentSettingsCompleted.value = true }
    let domainsToMigrate = Domain.allDomainsWithExlicitShieldSettings()
    // migrate global / default settings first, then site-specific
    braveShieldsSettings.migrateGlobalSettings()
    braveShieldsSettings.migrateShieldsToContentSettings(for: domainsToMigrate)
  }

  /// Migrates the HTTPS upgrade level onto upstream's HTTPS-Only Mode pref.
  /// Both `standard` and `strict` become enabled, the interstitial standard
  /// used to skip is now shown for any failed upgrade.
  private func migrateHTTPSUpgradeLevelPreference() {
    guard !Preferences.Migration.httpsOnlyModeCompleted.value else { return }
    profileController.profile.prefs.set(
      Preferences.Shields.httpsUpgradeLevel.isEnabled,
      forPath: kHttpsOnlyModeEnabled
    )
    Preferences.Migration.httpsOnlyModeCompleted.value = true
  }

  /// Migrates ads, trackers and bandwidth saved onto the Chromium prefs shared with desktop &
  /// Android. Bandwidth saved was never stored, so it is seeded from the per-item estimate.
  /// Writes absolute values since iOS never wrote these prefs before.
  private func migrateShieldStatsPreferences() {
    guard !Preferences.Migration.shieldStatsChromiumPrefsCompleted.value else { return }
    let prefs = profileController.profile.prefs
    prefs.set(
      UInt64(max(Preferences.BlockStats.adsCount.value, 0)),
      forPath: kAdsBlockedPrefName
    )
    prefs.set(
      UInt64(max(Preferences.BlockStats.trackersCount.value, 0)),
      forPath: kTrackersBlockedPrefName
    )
    prefs.set(
      UInt64(max(Preferences.BlockStats.fingerprintingCount.value, 0)),
      forPath: kFingerprintingBlockedPrefName
    )
    prefs.set(
      UInt64(max(BraveGlobalShieldStats.storedBandwidthSavedBytes, 0)),
      forPath: kBandwidthSavedBytesPrefName
    )
    Preferences.Migration.shieldStatsChromiumPrefsCompleted.value = true
  }

  /// Migrate sync passwords default value to enabled.
  /// If a user has a sync chain, but has not touched the sync passwords value,
  /// we do not want their passwords sync pref to enable so we assign the old
  /// default value.
  private func migrateSyncPasswordsDefault() {
    guard !Preferences.Migration.syncPasswordsEnabledByDefault.value else {
      // already ran this migration
      return
    }
    guard profileController.syncAPI.isInSyncGroup else {
      // user is not in a sync chain, so the
      // Preferences.Chromium.syncPasswordsEnabled default can be used
      return
    }
    guard !Preferences.Chromium.syncPasswordsEnabled.isValueStored else {
      // user has either enabled/disabled sync passwords, do not change it
      // from their explict set preference
      return
    }
    // user is currently using the `defaultValue`, which is updating from
    // disabled to enabled. Keep them on the old `defaultValue`
    Preferences.Chromium.syncPasswordsEnabled.value = false
    Preferences.Migration.syncPasswordsEnabledByDefault.value = true
  }

  private func migrateYouTubeQualityPreference() {
    Preferences.DeprecatedPreferences.youtubeHighQuality.migrate { value in
      let value = DeprecatedYoutubeHighQualityPreference(rawValue: value)
      if value != .off {
        profileController.profile.prefs.set(
          value == .on ? 1 : 2,
          forPath: kYouTubeAutoQualityMode
        )
      }
    }
  }

  private func migrateGPCPreference() {
    Preferences.DeprecatedPreferences.enableGPC.migrate { value in
      profileController.profile.prefs.set(value, forPath: kGlobalPrivacyControlEnabled)
    }
  }

  private func migrateMediaBackgroundingPreference() {
    Preferences.DeprecatedPreferences.mediaAutoBackgrounding.migrate { value in
      profileController.profile.prefs.set(value, forPath: kMediaBackgroundingEnabled)
    }
  }

  private func migrateBlockAllCookiesPreference() {
    Preferences.DeprecatedPreferences.blockAllCookies.migrate { value in
      profileController.profile.prefs.set(value, forPath: kBlockAllCookiesEnabled)
    }
  }

  private func migrateDefaultWalletPreferences() {
    // iOS only ever exposed `none` and `brave` (`WalletType`) as options, which
    // map onto the `DefaultWallet` values stored in the `PrefService`.
    func defaultWallet(from value: Int) -> BraveWallet.DefaultWallet {
      value == Preferences.DeprecatedPreferences.DeprecatedWalletType.none.rawValue
        ? .none : .braveWallet
    }
    Preferences.DeprecatedPreferences.defaultEthWallet.migrate { value in
      profileController.profile.prefs.set(
        defaultWallet(from: value).rawValue,
        forPath: kDefaultEthereumWallet
      )
    }
    Preferences.DeprecatedPreferences.defaultSolWallet.migrate { value in
      profileController.profile.prefs.set(
        defaultWallet(from: value).rawValue,
        forPath: kDefaultSolanaWallet
      )
    }
    Preferences.DeprecatedPreferences.defaultCardanoWallet.migrate { value in
      profileController.profile.prefs.set(
        defaultWallet(from: value).rawValue,
        forPath: kDefaultCardanoWallet
      )
    }
  }

  /// Migrates the deprecated top sites preferences to `Preferences.NewTabPage.topSitesMode`.
  private func migrateTopSitesModePreference() {
    // Collect before the guard so that the deprecated keys are always cleared, even on devices
    // that already have a mode and skip the write.
    var deprecatedRawValue: Int?
    var showNewTabFavourites: Bool?
    Preferences.DeprecatedPreferences.topSitesMode.migrate { deprecatedRawValue = $0 }
    Preferences.DeprecatedPreferences.showNewTabFavourites.migrate { showNewTabFavourites = $0 }
    guard !Preferences.NewTabPage.topSitesMode.isRawValueStored,
      let mode = BraveProfileMigrations.topSitesMode(
        forDeprecatedRawValue: deprecatedRawValue,
        showNewTabFavourites: showNewTabFavourites
      )
    else { return }
    Preferences.NewTabPage.topSitesMode.value = mode
  }

  /// The mode that the deprecated top sites preferences represent, or `nil` when neither was
  /// stored and `Preferences.NewTabPage.topSitesMode` should keep its default.
  ///
  /// Both deprecated preferences only carry whether top sites were shown, not which source they
  /// drew from: no release that wrote them could render most visited sites, so the new tab page
  /// checked the mode against `none` and nothing else.
  ///
  /// `showNewTabFavourites` wins when it is stored. 1.97.x is the only release where it was
  /// settable, and the only value its new tab page read, while the mode there was a launch time
  /// seed that nothing read. Every release since removes it on first launch and makes the mode
  /// settable, so a stored flag and a mode the user actually chose cannot coexist.
  ///
  /// A stored `mostVisited` is therefore the 1.97.x seed rather than a choice, and maps to
  /// `favourite` to preserve what the user was looking at. `none` is ambiguous: it means `none`
  /// up to 1.98.x but `favourite` from 1.99.x. It is read as `none` to honour an explicit opt out
  /// by the far larger release channel, which resets testers who picked favourites.
  static func topSitesMode(
    forDeprecatedRawValue deprecatedRawValue: Int?,
    showNewTabFavourites: Bool?
  ) -> TopSitesMode? {
    if let showNewTabFavourites {
      return showNewTabFavourites ? .favourite : TopSitesMode.none
    }
    if let deprecatedRawValue {
      return deprecatedRawValue == DeprecatedTopSitesMode.none.rawValue
        ? TopSitesMode.none : .favourite
    }
    return nil
  }

  /// Migrates deprecated `backgroundMediaTypeRaw` to `kBraveAdsSponsoredEnabledPrefName`.
  /// Must run after `Preferences.migrateBackgroundSponsoredImages()`, which
  /// migrates `backgroundMediaTypeRaw` from the older
  /// `backgroundSponsoredImages` pref.
  private func migrateSponsoredAdsEnabledPreference() {
    Preferences.DeprecatedPreferences.backgroundMediaTypeRaw.migrate { rawValue in
      profileController.profile.prefs.set(
        BraveProfileMigrations.isSponsoredAdsEnabled(forBackgroundMediaTypeRawValue: rawValue),
        forPath: kBraveAdsSponsoredEnabledPrefName
      )
    }
  }

  static func isSponsoredAdsEnabled(forBackgroundMediaTypeRawValue rawValue: Int) -> Bool {
    rawValue != DeprecatedBackgroundMediaType.defaultImages.rawValue
  }

  // Prune Wallet dApps Permission
  // ref: brave/internal#1937
  private func pruneWalletDAppsPermissions() {
    guard !Preferences.Wallet.pruneDAppsPermissionsCompleted.value else { return }
    Task { @MainActor in
      for coin in WalletConstants.supportedCoinTypes(.dapps) {
        await Domain.clearAllWalletPermissions(for: coin)
      }
      Preferences.Wallet.pruneDAppsPermissionsCompleted.value = true
    }
  }
}

public class BraveLocalStateMigration {
  let localState: any PrefService
  public init(localState: any PrefService) {
    self.localState = localState
  }

  public func launchMigrations() {
    migrateDAUPingPreference()
    migrateDAULastLaunchInfoPreference()
    migrateAdsPreferences()
    migrateReferralPreferences()
  }

  private func migrateDAUPingPreference() {
    Preferences.DeprecatedPreferences.sendUsagePing.migrate { value in
      localState.set(value, forPath: kStatsReportingEnabledPrefName)
    }
  }

  private func migrateDAULastLaunchInfoPreference() {
    Preferences.DeprecatedPreferences.lastLaunchInfo.migrate { value in
      guard let lastPingTimestamp = value?.first else { return }

      if !Preferences.DAU.firstPingParam.isValueStored {
        Preferences.DAU.firstPingParam.value = false
      }

      let date = Date(timeIntervalSince1970: TimeInterval(lastPingTimestamp))
      localState.set(DAU.dateFormatter.string(from: date), forPath: kLastCheckYMDPrefName)
    }
  }

  private func migrateAdsPreferences() {
    guard !localState.hasPref(forPath: kBraveAdsFirstRunAtPrefName) else { return }

    let installationDate = Preferences.P3A.installationDate.value
    if let installationDate = installationDate {
      adsRewardsLog.debug("Migrated ads first-run date: \(installationDate)")
    }

    let firstRunAt = installationDate ?? Date()
    localState.set(firstRunAt, forPath: kBraveAdsFirstRunAtPrefName)
  }

  /// Number of finalization checks the referrals service performs before giving up.
  static let referralFinalizationAttemptLimit = 30

  /// Migrates referral state from `Preferences.URP` to the local state prefs used by
  /// `BraveReferralsService`. Must run before the service is started.
  private func migrateReferralPreferences() {
    guard !Preferences.Migration.referralsLocalStateCompleted.value else { return }
    defer { Preferences.Migration.referralsLocalStateCompleted.value = true }

    // Existing installs need a first run time that predates this migration, otherwise the
    // service would restart its 30 day finalization and 90 day promo code deletion windows.
    if !localState.hasPref(forPath: kReferralFirstRunTimestampPrefName),
      let installationDate = Preferences.P3A.installationDate.value
        ?? Preferences.DAU.installationDate.value ?? DAU.weekOfInstallDate
    {
      localState.set(installationDate, forPath: kReferralFirstRunTimestampPrefName)
    }

    let isReferralCodeExpired = Preferences.URP.referralCodeDeleteDate.value.map {
      Date().timeIntervalSince1970 >= $0
    }
    if let referralCode = Preferences.URP.referralCode.value, !referralCode.isEmpty,
      isReferralCodeExpired != true
    {
      localState.set(referralCode, forPath: kReferralPromoCodePrefName)
    }

    if let downloadId = Preferences.URP.downloadId.value, !downloadId.isEmpty {
      localState.set(downloadId, forPath: kReferralDownloadIDPrefName)
    }

    // The countdown starts at the attempt limit and is decremented after each check, while the
    // service counts attempts upwards.
    if let retryCountdown = Preferences.URP.retryCountdown.value {
      let limit = BraveLocalStateMigration.referralFinalizationAttemptLimit
      let attemptCount = limit - min(max(retryCountdown, 0), limit)
      localState.set(attemptCount, forPath: kReferralAttemptCountPrefName)
    }

    // The next check date is stored, while the service stores the time of the last check and
    // waits a day after it.
    if let nextCheckDate = Preferences.URP.nextCheckDate.value {
      localState.set(
        Date(timeIntervalSince1970: nextCheckDate - 1.days),
        forPath: kReferralAttemptTimestampPrefName
      )
    }

    // A completed lookup means the referral was already reported to the server. Installs that
    // predate the lookup preference never perform one, so only a fresh install or an outstanding
    // lookup is left for the service to initialize.
    let isLookupOutstanding =
      Preferences.URP.referralLookupOutstanding.value ?? Preferences.General.isFirstLaunch.value
    if !isLookupOutstanding {
      localState.set(true, forPath: kReferralInitializationPrefName)
    }

    Preferences.URP.referralCode.reset()
    Preferences.URP.referralCodeDeleteDate.reset()
    Preferences.URP.downloadId.reset()
    Preferences.URP.retryCountdown.reset()
    Preferences.URP.nextCheckDate.reset()
    Preferences.URP.referralLookupOutstanding.reset()
  }
}

public class Migration {

  public init() {}

  public func launchMigrations(keyPrefix: String) {
    Preferences.migratePreferences(keyPrefix: keyPrefix)
    Preferences.migrateWalletPreferences()
    Preferences.migrateAdAndTrackingProtection()
    Preferences.migrateHTTPSUpgradeLevel()
    Preferences.migrateBackgroundSponsoredImages()
    Preferences.migrateBookmarksButtonInToolbar()
    Preferences.migrateShortcutsButtonOniPad()
    Preferences.migrateReaderModeStyle()
    Preferences.migrateYoutubeHighQualityDefault()

    if Preferences.General.isFirstLaunch.value {
      if UIDevice.current.userInterfaceIdiom == .phone {
        // Default Value for preference of tab bar visibility for new users changed to landscape only
        Preferences.General.tabBarVisibility.value = TabBarVisibility.landscapeOnly.rawValue
      }
      // Default url bar location for new users is bottom
      Preferences.General.isUsingBottomBar.value = true
      Preferences.Playlist.firstLoadAutoPlay.value = true
    }
  }

  public static func migrateLostTabsActiveWindow() {
    if UIApplication.shared.supportsMultipleScenes { return }
    if Preferences.Migration.lostTabsWindowIDMigration.value { return }

    var sessionWindows = SessionWindow.all()
    var activeWindow = sessionWindows.first(where: { $0.isSelected })
    if activeWindow == nil {
      activeWindow = sessionWindows.removeFirst()
    }

    guard let activeWindow = activeWindow else {
      Preferences.Migration.lostTabsWindowIDMigration.value = true
      return
    }

    let windowIds = UIApplication.shared.openSessions
      .compactMap({ BrowserState.getWindowId(from: $0) })
      .filter({ $0 != activeWindow.windowId.uuidString })

    let zombieTabs =
      sessionWindows
      .filter({ windowIds.contains($0.windowId.uuidString) })
      .compactMap({
        $0.sessionTabs
      })
      .flatMap({ $0 })

    if !zombieTabs.isEmpty {
      let activeURLs = activeWindow.sessionTabs?.compactMap({ $0.url }) ?? []

      // Restore private tabs if persistency is enabled
      if Preferences.Privacy.persistentPrivateBrowsing.value {
        zombieTabs.filter({ $0.isPrivate }).forEach {
          if let url = $0.url, !activeURLs.contains(url) {
            SessionTab.move(tab: $0.tabId, toWindow: activeWindow.windowId)
          }
        }
      }

      // Restore regular tabs
      zombieTabs.filter({ !$0.isPrivate }).forEach {
        if let url = $0.url, !activeURLs.contains(url) {
          SessionTab.move(tab: $0.tabId, toWindow: activeWindow.windowId)
        }
      }
    }

    Preferences.Migration.lostTabsWindowIDMigration.value = true
  }

  public static func migrateAdsConfirmations(for configuration: BraveRewards.Configuration) {
    // To ensure after a user launches 1.21 that their ads confirmations, viewed count and
    // estimated payout remain correct.
    //
    // This hack is unfortunately neccessary due to a missed migration path when moving
    // confirmations from ledger to ads, we must extract `confirmations.json` out of ledger's
    // state file and save it as a new file under the ads directory.
    let base = configuration.storageURL
    let ledgerStateContainer = base.appendingPathComponent("ledger/random_state.plist")
    let adsConfirmations = base.appendingPathComponent("ads/confirmations.json")
    let fm = FileManager.default

    if !fm.fileExists(atPath: ledgerStateContainer.path)
      || fm.fileExists(atPath: adsConfirmations.path)
    {
      // Nothing to migrate or already migrated
      return
    }

    do {
      let contents = NSDictionary(contentsOfFile: ledgerStateContainer.path)
      guard let confirmations = contents?["confirmations.json"] as? String else {
        adsRewardsLog.debug("No confirmations found to migrate in ledger's state container")
        return
      }
      try confirmations.write(toFile: adsConfirmations.path, atomically: true, encoding: .utf8)
    } catch {
      adsRewardsLog.error(
        "Failed to migrate confirmations.json to ads folder: \(error.localizedDescription)"
      )
    }
  }
}

extension Migration {
  /// Migrations that need to be run after data is loaded
  @MainActor public static func postDataLoadMigration() {
    // TODO(https://github.com/brave/brave-browser/issues/61088)
    // remove Shields migration code & CoreData attributes
    migrateShieldLevel()
    migratePlaylistLastPlayedDate()
  }

  @MainActor private static func migratePlaylistLastPlayedDate() {
    guard !Preferences.Migration.playlistLastPlayedDateMigrationCompleted.value else { return }
    PlaylistItem.migrateLastPlayedDate { success in
      guard success else { return }
      Preferences.Migration.playlistLastPlayedDateMigrationCompleted.value = true
    }
  }

  /// Migrate the shield level from the previous on/off toggle to the new ShieldLevel picker
  @available(*, deprecated, message: "Use BraveShieldsTabHelper and/or content settings instead.")
  @MainActor private static func migrateShieldLevel() {
    guard
      !Preferences.Migration
        .domainAdBlockAndTrackingProtectionShieldLevelCompleted.value
    else {
      return
    }
    let domains = Domain.allDomainsWithMigratableShieldLevel()
    for domain in domains ?? [] {
      domain.migrateShieldLevel()
    }
    Preferences.Migration
      .domainAdBlockAndTrackingProtectionShieldLevelCompleted.value = true
  }
}

private enum DeprecatedYoutubeHighQualityPreference: String {
  case wifi
  case on
  case off
}

/// The raw values stored under `newtabpage.topsites-mode`.
///
/// 1.99.x inserted `none` at 0 and shifted the rest while reusing the key, so the same integer
/// means different things depending on which release wrote it. These are the values as written up
/// to 1.98.x.
private enum DeprecatedTopSitesMode: Int {
  case mostVisited = 0
  case favourite = 1
  case none = 2
}

private enum DeprecatedBackgroundMediaType: Int {
  case defaultImages = 0
  case sponsoredImages = 1
  // Video NTT was removed, but existing users' stored
  // preference may still have this value.
  case sponsoredImagesAndVideos = 2
}

extension Preferences {
  fileprivate final class DeprecatedPreferences {
    static let sendUsagePing = Option<Bool>(key: "dau.send-usage-ping", default: true)

    /// Superseded by `brave.stats.last_ping_date` in local state.
    static let lastLaunchInfo = Option<[Int]?>(
      key: "dau.last-launch-info",
      default: nil
    )

    static let blockAdsAndTracking = Option<Bool>(
      key: "shields.block-ads-and-tracking",
      default: true
    )

    /// Websites will be upgraded to HTTPS if a loaded page attempts to use HTTP
    public static let httpsEverywhere = Option<Bool>(
      key: "shields.https-everywhere",
      default: true
    )

    /// Whether sponsored images are included into the background image rotation
    static let backgroundSponsoredImages = Option<Bool>(
      key: "newtabpage.background-sponsored-images",
      default: true
    )

    /// Whether favourites were shown in the new tab page.
    ///
    /// 1.97.x is the only release where this was settable, and the only value its new tab page
    /// read. Superseded by `topSitesMode`.
    static let showNewTabFavourites = Option<Bool>(
      key: "newtabpage.show-newtab-favourites",
      default: true
    )

    /// Mode to display tiles in the new tab page.
    ///
    /// Superseded by `Preferences.NewTabPage.topSitesMode`, which uses a different key because
    /// values stored here are ambiguous. See `DeprecatedTopSitesMode`.
    static let topSitesMode = Option<Int>(
      key: "newtabpage.topsites-mode",
      default: DeprecatedTopSitesMode.favourite.rawValue
    )

    /// Used to specify the type of background media to display.
    /// Superseded by the `kSponsoredEnabled` PrefService pref.
    static let backgroundMediaTypeRaw = Option<Int>(
      key: "newtabpage.background-media-type",
      default: DeprecatedBackgroundMediaType.sponsoredImages.rawValue
    )

    /// Specifies whether the bookmark button is present on toolbar
    static let showBookmarkToolbarShortcut = Option<Bool>(
      key: "general.show-bookmark-toolbar-shortcut",
      default: UIDevice.isIpad
    )

    /// Sets Desktop UA for iPad by default (iOS 13+ & iPad only).
    /// Do not read it directly, prefer to use `UserAgent.shouldUseDesktopMode` instead.
    static let alwaysRequestDesktopSite = Option<Bool>(
      key: "general.always-request-desktop-site",
      default: UIDevice.current.userInterfaceIdiom == .pad
    )

    /// Whether or not to block popups from websites automaticaly
    static let blockPopups = Option<Bool>(key: "general.block-popups", default: true)

    /// Controls whether or not youtube videos should play with the highest quality by default
    static let youtubeHighQuality = Option<String>(
      key: "general.youtube-high-quality",
      default: DeprecatedYoutubeHighQualityPreference.off.rawValue
    )

    /// A boolean value inidicating if GPC is enabled
    public static var enableGPC = Preferences.Option<Bool>(
      key: "shields.enable-gpc",
      default: true
    )

    /// Controls whether or not media should continue playing in the background
    static let mediaAutoBackgrounding = Option<Bool>(
      key: "general.media-auto-backgrounding",
      default: false
    )

    /// Blocks all cookies and access to local storage
    static let blockAllCookies = Option<Bool>(
      key: "privacy.block-all-cookies",
      default: false
    )

    enum DeprecatedWalletType: Int, CaseIterable {
      case none
      case brave
    }

    /// The default wallet to use for Ethereum to communicate with web3.
    /// Superseded by `kDefaultEthereumWallet` in the profile `PrefService`.
    static let defaultEthWallet = Option<Int>(
      key: "wallet.default-wallet",
      default: DeprecatedWalletType.brave.rawValue
    )

    /// The default wallet to use for Solana to communicate with web3.
    /// Superseded by `kDefaultSolanaWallet` in the profile `PrefService`.
    static let defaultSolWallet = Option<Int>(
      key: "wallet.default-sol-wallet",
      default: DeprecatedWalletType.brave.rawValue
    )

    /// The default wallet to use for Cardano to communicate with web3.
    /// Superseded by `kDefaultCardanoWallet` in the profile `PrefService`.
    static let defaultCardanoWallet = Option<Int>(
      key: "wallet.default-cardano-wallet",
      default: DeprecatedWalletType.brave.rawValue
    )
  }

  /// Migration preferences
  internal final class Migration {
    static let completed = Option<Bool>(key: "migration.completed", default: false)

    /// A new preference key will be introduced in 1.44.x, indicates if Wallet Preferences migration has completed
    static let walletProviderAccountRequestCompleted =
      Option<Bool>(key: "migration.wallet-provider-account-request-completed", default: false)

    static let tabMigrationToInteractionStateCompleted = Option<Bool>(
      key: "migration.tab-to-interaction-state",
      default: false
    )

    /// A more complicated ad blocking and tracking protection preference  in `1.52.x`
    /// allows a user to select between `standard`, `aggressive` and `disabled` instead of a simple on/off `Bool`
    static let adBlockAndTrackingProtectionShieldLevelCompleted = Option<Bool>(
      key: "migration.ad-block-and-tracking-protection-shield-level-completed",
      default: false
    )

    /// A per domain ad blocking and tracking protection preference  in `1.69.x`
    /// allows a user to select between `standard`, `aggressive` and `disabled`
    /// instead of a simple on/off `Bool` on the domain level
    static let domainAdBlockAndTrackingProtectionShieldLevelCompleted = Option<Bool>(
      key: "migration.domain-ad-block-and-tracking-protection-shield-level-completed",
      default: false
    )

    /// A more complicated https upgrades preference
    /// allows a user to select between `standard`, `strict` and `disabled` instead of a simple on/off `Bool`
    static let httpsUpgradesLivelCompleted = Option<Bool>(
      key: "migration.https-upgrades-level-completed",
      default: false
    )

    /// The https upgrades preference is a simple on/off `Bool` again when using
    /// upstream's HTTPS upgrades, stored in the profile `PrefService`
    static let httpsOnlyModeCompleted = Option<Bool>(
      key: "migration.https-only-mode-completed",
      default: false
    )

    static let lostTabsWindowIDMigration = Option<Bool>(
      key: "migration.lost-tabs-window-id-two",
      default: !UIApplication.shared.supportsMultipleScenes
    )

    static let backgroundSponsoredImagesCompleted = Option<Bool>(
      key: "migration.newtabpage-background-sponsored-images",
      default: false
    )

    static let migratedBookmarksButtonInToolbar = Option<Bool>(
      key: "migration.bookmarks-button-in-toolbar",
      default: false
    )

    static let migratedShortcutsButtonOniPad = Option<Bool>(
      key: "migration.shortcuts-button-on-ipad",
      default: false
    )

    static let migratedReaderModeStyle = Option<Bool>(
      key: "migration.reader-mode-style",
      default: false
    )

    static let youtubeHighQualityDefault = Option<Bool>(
      key: "migration.youtube-high-quality-default",
      default: false
    )

    /// Migrated sync passwords to enabled by default.
    static let syncPasswordsEnabledByDefault = Option<Bool>(
      key: "migration.sync-passwords-enabled-by-default",
      default: false
    )

    /// Migrated ads/trackers/bandwidth saved stats into the profile `PrefService`
    static let shieldStatsChromiumPrefsCompleted = Option<Bool>(
      key: "migration.shield-stats-chromium-prefs-completed",
      default: false
    )

    /// Whether the one-time `lastPlayedDate` migration has completed after the Model36 upgrade.
    static let playlistLastPlayedDateMigrationCompleted = Option<Bool>(
      key: "migration.playlist-last-played-date-completed",
      default: false
    )

    /// Whether referral state has been moved from `Preferences.URP` to local state.
    static let referralsLocalStateCompleted = Option<Bool>(
      key: "migration.referrals-local-state-completed",
      default: false
    )
  }

  /// Migrate a given key from `Prefs` into a specific option
  fileprivate class func migrate<T>(
    keyPrefix: String,
    key: String,
    to option: Preferences.Option<T>,
    transform: ((T) -> T)? = nil
  ) {
    let userDefaults = UserDefaults(suiteName: AppInfo.sharedContainerIdentifier)
    let profileKey = "\(keyPrefix)\(key)"
    // Have to do two checks because T may be an Optional, since object(forKey:) returns Any? it will succeed
    // as casting to T if T is Optional even if the key doesnt exist.
    let value = userDefaults?.object(forKey: profileKey)
    if value != nil, let value = value as? T {
      if let transform = transform {
        option.value = transform(value)
      } else {
        option.value = value
      }
      userDefaults?.removeObject(forKey: profileKey)
    } else {
      Logger.module.info("Could not migrate legacy pref with key: \"\(profileKey)\".")
    }
  }

  /// Migrate the users preferences from prior versions of the app (<2.0)
  fileprivate class func migratePreferences(keyPrefix: String) {
    if Preferences.Migration.completed.value {
      return
    }

    // Wrapper around BraveShared migrate, to automate prefix injection
    func migrate<T>(key: String, to option: Preferences.Option<T>, transform: ((T) -> T)? = nil) {
      self.migrate(keyPrefix: keyPrefix, key: key, to: option, transform: transform)
    }

    // General
    migrate(key: "saveLogins", to: Preferences.General.saveLogins)
    migrate(key: "kPrefKeyTabsBarShowPolicy", to: Preferences.General.tabBarVisibility)

    // Search
    migrate(key: "search.orderedEngineNames", to: Preferences.Search.orderedEngines)
    migrate(key: "search.disabledEngineNames", to: Preferences.Search.disabledEngines)
    migrate(key: "search.suggestions.show", to: Preferences.Search.showSuggestions)
    migrate(key: "search.suggestions.showOptIn", to: Preferences.Search.shouldShowSuggestionsOptIn)
    migrate(key: "search.default.name", to: Preferences.Search.defaultEngineName)
    migrate(key: "search.defaultprivate.name", to: Preferences.Search.defaultPrivateEngineName)

    // Privacy
    migrate(key: "privateBrowsingAlwaysOn", to: Preferences.Privacy.privateBrowsingOnly)
    migrate(key: "clearprivatedata.toggles", to: Preferences.Privacy.clearPrivateDataToggles)

    // Make sure to unlock all directories that may have been locked in 1.6 private mode
    let baseDir = NSSearchPathForDirectoriesInDomains(.libraryDirectory, .userDomainMask, true)[0]
    [baseDir + "/WebKit", baseDir + "/Caches"].forEach {
      do {
        try FileManager.default.setAttributes(
          [.posixPermissions: NSNumber(value: 0o755 as Int16)],
          ofItemAtPath: $0
        )
      } catch {
        Logger.module.error("Failed setting the directory attributes for \($0)")
      }
    }

    // Shields
    migrate(key: "braveBlockAdsAndTracking", to: DeprecatedPreferences.blockAdsAndTracking)
    migrate(key: "braveHttpsEverywhere", to: DeprecatedPreferences.httpsEverywhere)
    migrate(key: "noscript_on", to: Preferences.Shields.blockScripts)
    migrate(key: "fingerprintprotection_on", to: Preferences.Shields.fingerprintingProtection)
    migrate(key: "braveAdblockUseRegional", to: Preferences.Shields.useRegionAdBlock)

    // DAU
    migrate(key: "week_of_installation", to: Preferences.DAU.weekOfInstallation)

    // Block Stats
    migrate(key: "adblock", to: Preferences.BlockStats.adsCount)
    migrate(key: "tracking_protection", to: Preferences.BlockStats.trackersCount)
    migrate(key: "fp_protection", to: Preferences.BlockStats.fingerprintingCount)
    migrate(key: "safebrowsing", to: Preferences.BlockStats.phishingCount)

    Preferences.Migration.completed.value = true
  }

  fileprivate class func migrateAdAndTrackingProtection() {
    guard !Migration.adBlockAndTrackingProtectionShieldLevelCompleted.value else { return }

    // Migrate old tracking protection setting to new BraveShields setting
    DeprecatedPreferences.blockAdsAndTracking.migrate { isEnabled in
      if !isEnabled {
        // We only need to migrate `disabled`. `standard` is the default.
        Preferences.Shields.blockAdsAndTrackingLevel = .disabled
      }
    }

    Migration.adBlockAndTrackingProtectionShieldLevelCompleted.value = true
  }

  fileprivate class func migrateHTTPSUpgradeLevel() {
    // If the feature flag for https by default is off but we've already stored a user pref for it
    // then assign that enabled level a preference so that if a user toggles HTTPS Everywhere off
    // and on it will correctly set the underlying upgrade level to the level they had set when
    // the feature flag was on.
    if !FeatureList.kBraveHttpsByDefault.enabled {
      Preferences.Shields.httpsUpgradePriorEnabledLevel = Preferences.Shields.httpsUpgradeLevel
    }
    guard !Migration.httpsUpgradesLivelCompleted.value else { return }

    // Migrate old tracking protection setting to new BraveShields setting
    DeprecatedPreferences.httpsEverywhere.migrate { isEnabled in
      Preferences.Shields.httpsUpgradeLevel = isEnabled ? .standard : .disabled
    }

    Migration.adBlockAndTrackingProtectionShieldLevelCompleted.value = true
  }

  /// Migrate Wallet Preferences from version <1.43
  fileprivate class func migrateWalletPreferences() {
    guard Preferences.Migration.walletProviderAccountRequestCompleted.value != true else { return }

    // Migrate `allowDappProviderAccountRequests` to `allowEthProviderAccess`
    migrate(
      keyPrefix: "",
      key: "wallet.allow-eth-provider-account-requests",
      to: Preferences.Wallet.allowEthProviderAccess
    )

    Preferences.Migration.walletProviderAccountRequestCompleted.value = true
  }

  fileprivate class func migrateBackgroundSponsoredImages() {
    guard !Migration.backgroundSponsoredImagesCompleted.value else { return }

    // Migrate old Background Sponsored Images setting
    DeprecatedPreferences.backgroundSponsoredImages.migrate { isEnabled in
      let backgroundMediaType: DeprecatedBackgroundMediaType =
        isEnabled ? .sponsoredImages : .defaultImages
      DeprecatedPreferences.backgroundMediaTypeRaw.value = backgroundMediaType.rawValue
    }

    Migration.backgroundSponsoredImagesCompleted.value = true
  }

  fileprivate class func migrateBookmarksButtonInToolbar() {
    guard !Migration.migratedBookmarksButtonInToolbar.value else { return }

    DeprecatedPreferences.showBookmarkToolbarShortcut.migrate { isEnabled in
      Preferences.General.toolbarShortcutButton.value =
        isEnabled ? WidgetShortcut.bookmarks.rawValue : nil
    }

    Migration.migratedBookmarksButtonInToolbar.value = true
  }

  // Migrate new default nil value on iPads to bookmarks button since that was what was always
  // showing on iPads until the default value was fixed
  fileprivate class func migrateShortcutsButtonOniPad() {
    guard !Migration.migratedShortcutsButtonOniPad.value, UIDevice.isIpad else { return }

    if Preferences.General.toolbarShortcutButton.value == nil {
      Preferences.General.toolbarShortcutButton.value = WidgetShortcut.bookmarks.rawValue
    }

    Migration.migratedShortcutsButtonOniPad.value = true
  }

  fileprivate class func migrateReaderModeStyle() {
    guard !Migration.migratedReaderModeStyle.value,
      let userDefaults = UserDefaults(suiteName: AppInfo.sharedContainerIdentifier)
    else {
      return
    }

    if let style = userDefaults.object(forKey: "profile.readermode.style") as? [String: Any] {
      Preferences.ReaderMode.style.value = ReaderModeStyle(dict: style)?.encode()
      userDefaults.removeObject(forKey: "profile.readermode.style")
    }

    Migration.migratedReaderModeStyle.value = true
  }

  fileprivate class func migrateYoutubeHighQualityDefault() {
    guard !Migration.youtubeHighQualityDefault.value else {
      return
    }

    Preferences.DeprecatedPreferences.youtubeHighQuality.value =
      DeprecatedYoutubeHighQualityPreference.off.rawValue
    Migration.youtubeHighQualityDefault.value = true
  }
}

extension Preferences.Option {
  /// Migrate this preference to another one using the given transform
  ///
  /// This method will return any stored value (if it is available). If nothing is stored, the callback is not triggered.
  /// Any stored value is then removed from the container.
  fileprivate func migrate(onStoredValue: ((ValueType) -> Void)) {
    // Have to do two checks because T may be an Optional, since object(forKey:) returns Any? it will succeed
    // as casting to T if T is Optional even if the key doesnt exist.
    if let value = container.object(forKey: key) {
      if let value = value as? ValueType {
        onStoredValue(value)
      }

      container.removeObject(forKey: key)
    } else {
      Logger.module.info("Could not migrate legacy pref with key: \"\(self.key)\".")
    }
  }

  fileprivate var isValueStored: Bool {
    (container.object(forKey: key) as? ValueType) != nil
  }
}

extension Preferences.Option where ValueType: RawRepresentable {
  /// Whether a value is stored in the container.
  ///
  /// `isValueStored` cannot be used here: the container holds the raw value rather than a
  /// `ValueType`, so the cast it performs never succeeds.
  var isRawValueStored: Bool {
    (container.object(forKey: key) as? ValueType.RawValue) != nil
  }
}
