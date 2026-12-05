// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveWidgetsModels
import Foundation
import Preferences
import Shared
import Strings
import UIKit
import Web

enum TabBarVisibility: Int, CaseIterable {
  case never
  case always
  case landscapeOnly
}

/// Raw values are spelled out so that reordering, inserting or renaming a case cannot remap
/// already stored preferences, which is what broke the integer backed predecessor.
public enum TopSitesMode: String, CaseIterable, Identifiable {
  case none = "none"
  case mostVisited = "most-visited"
  case favourite = "favourite"

  public var id: Self { self }

  /// Whether or not top sites are shown at all.
  ///
  /// Enabling sets the mode to `favourite`.
  public var isEnabled: Bool {
    get { self != .none }
    set { self = newValue ? .favourite : .none }
  }

  public var title: String {
    switch self {
    case .none: return Strings.NTP.topsitesTypeNone
    case .mostVisited: return Strings.NTP.topsitesTypeMostVisited
    case .favourite: return Strings.NTP.topsitesTypeFavorites
    }
  }
}

extension Preferences {
  public enum AutoCloseTabsOption: Int, CaseIterable {
    case manually
    case oneDay, oneWeek, oneMonth

    /// Return time interval when to remove old tabs, or nil if no tabs should be removed.
    public var timeInterval: TimeInterval? {
      switch self {
      case .manually: return nil
      case .oneDay: return 1.days
      case .oneWeek: return 7.days
      case .oneMonth: return 30.days
      }
    }
  }
}

// MARK: - User Preferences
extension Preferences {
  final public class General {
    /// Whether this is the first time user has ever launched Brave after intalling. *Should never be set to `true` manually!*
    public static let isFirstLaunch = Option<Bool>(key: "general.first-launch", default: true)
    /// Whether or not to save logins in Brave
    static let saveLogins = Option<Bool>(key: "general.save-logins", default: true)
    /// Controls how the tab bar should be shown (or not shown)
    static let tabBarVisibility = Option<Int>(
      key: "general.tab-bar-visiblity",
      default: TabBarVisibility.always.rawValue
    )
    /// After what time unused tabs should be auto-removed at app launch.
    static let autocloseTabs = Option<Int>(
      key: "general.autoclose-tabs",
      default: AutoCloseTabsOption.manually.rawValue
    )
    /// Defines the user's normal browsing theme
    /// `system`, follows the current OS display mode
    public static let themeNormalMode = Option<String>(
      key: "general.normal-mode-theme",
      default: DefaultTheme.system.rawValue
    )
    /// Specifies If Night Mode is enabled
    public static let nightModeEnabled = Option<Bool>(
      key: "general.night-mode-enabled",
      default: false
    )
    /// Specifies whether the bookmark button is present on toolbar
    public static let toolbarShortcutButton = Option<Int?>(
      key: "general.show-bookmark-toolbar-shortcut",
      default: nil
    )
    /// Controls whether or not to show the last visited bookmarks folder
    static let showLastVisitedBookmarksFolder = Option<Bool>(
      key: "general.bookmarks-show-last-visited-bookmarks-folder",
      default: true
    )

    /// Whether or not link preview upon long press action should be shown.
    static let enableLinkPreview = Option<Bool>(key: "general.night-mode", default: true)

    /// Whether a default browser callout was dismissed.
    /// It should apply to all kinds of callouts: banner on NTP, at-launch modal etc.
    static let defaultBrowserCalloutDismissed =
      Option<Bool>(key: "general.default-browser-callout-dismissed", default: false)

    /// Whether or not the app (in regular browsing mode) will follow universal links
    static let followUniversalLinks = Option<Bool>(
      key: "general.follow-universal-links",
      default: true
    )

    /// Whether or not the app will always load YouTube in Brave
    public static let keepYouTubeInBrave = Option<Bool>(
      key: "general.follow-universal-links.youtube",
      default: false
    )

    /// Whether or not the pull-to-refresh control is added to web views
    static let enablePullToRefresh = Option<Bool>(
      key: "general.enable-pull-to-refresh",
      default: true
    )

    /// Global Page Zoom-Level
    static var defaultPageZoomLevel = Option<Double>(
      key: "general.default-page-zoom-level",
      default: 1.0
    )

    static let isUsingBottomBar = Option<Bool>(key: "general.bottom-bar", default: false)

    /// The last time the app opened and handed a http or https url
    static let lastHTTPURLOpenedDate = Option<Date?>(
      key: "general.last-url-opened-date",
      default: nil
    )

    /// Cache for Apple's isDefault API results (14-day validity)
    static let isDefaultAPILastResult = Option<Bool?>(
      key: "general.isdefault-api-last-result",
      default: nil
    )
    static let isDefaultAPILastCheckDate = Option<Date?>(
      key: "general.isdefault-api-last-check-date",
      default: nil
    )
    static let isDefaultAPILastResultDate = Option<Date?>(
      key: "general.isdefault-api-last-result-date",
      default: nil
    )
    /// Whether or not automatically bring up keyboard when select a new tab
    public static let openKeyboardOnNTPSelection = Option<Bool>(
      key: "general.open-keyboard-on-ntp-selection",
      default: false
    )
    /// Whether or not open link in quickview mode
    public static let openLinkInQuickViewMode: Option<Bool> = .init(
      key: "general.open-link-in-quickview-mode",
      default: true
    )
    /// Whether or not brave has shown a prompt to users to confirm later continue opening links in QuickView
    public static let openLinkInQuickViewModeConfirmationShown: Option<Bool> = .init(
      key: "general.open-link-in-quickview-mode-confirmation-shown",
      default: false
    )
    /// Whether or not the crash reporting alert has been shown at least once
    public static let crashReportingOptInShown: Option<Bool> = .init(
      key: "general.crash-reporting-opt-in-shown",
      default: false
    )

    public static let toolbarGesturesEnabled: Option<Bool> = .init(
      key: "general.toolbar-gestures-enabled",
      default: true
    )
  }

  final public class Search {
    /// Whether or not to show suggestions while the user types
    public static let showSuggestions = Option<Bool>(key: "search.show-suggestions", default: false)
    /// If the user should see the show suggetsions opt-in
    public static let shouldShowSuggestionsOptIn = Option<Bool>(
      key: "search.show-suggestions-opt-in",
      default: true
    )
    /// A list of disabled search engines, by `shortName`. Superseded by `quickSearchDisabled`;
    /// nothing writes it anymore, but `migrateQuickSearchIfNeeded` still reads it to carry an
    /// upgrading user's choices over, so it must outlive that migration.
    static let disabledEngines = Option<[String]?>(key: "search.disabled-engines", default: nil)
    /// Available search engines by `shortName`, default engine first, or nil if they have not
    /// been set up yet. No longer orders the quick search row — see `quickSearchOrder`.
    static let orderedEngines = Option<[String]?>(key: "search.ordered-engines", default: nil)
    /// The default selected search engine in regular mode
    public static let defaultEngineName = Option<String?>(key: "search.default.name", default: nil)
    /// The default selected search engine in private mode
    static let defaultPrivateEngineName = Option<String?>(
      key: "search.defaultprivate.name",
      default: nil
    )
    /// The independently selected engine for Tor tabs.
    static let defaultTorEngineName = Option<String?>(
      key: "search.defaulttor.name", default: "braveSearch"
    )
    /// Whether or not to show recent searches
    static let shouldShowRecentSearches = Option<Bool>(
      key: "search.should-show-recent-searches",
      default: false
    )
    /// Whether or not to show recent searches opt-in
    static let shouldShowRecentSearchesOptIn = Option<Bool>(
      key: "search.should-show-recent-searches.opt-in",
      default: true
    )
    /// Whether or not to show suggestions from browser `Open Tabs & Bookmarks & History` while the user types
    static let showBrowserSuggestions = Option<Bool>(
      key: "search.show-browser-suggestions",
      default: true
    )
    /// How many times Brave Search websites has asked the user to check whether Brave Search can be set as a default
    static let braveSearchDefaultBrowserPromptCount =
      Option<Int>(key: "search.brave-search-default-website-prompt", default: 0)
    /// Whether we should override DSE to Yahoo! JAPAN search engine for Japan region
    public static let shouldOverrideDSEForJapanRegion = Option<Bool>(
      key: "search.should-override-dse-jp-region",
      default: true
    )
    /// Whether or not Yahoo! JAPAN search engine phase one has been completed
    public static let yahooJPPhaseOneCompleted = Option<Bool>(
      key: "search.yahoo-jp-phase-one-completed",
      default: false
    )
    /// Whether or not Yahoo! JAPAN search engine phase two has been completed
    public static let yahooJPPhaseTwoCompleted = Option<Bool>(
      key: "search.yahoo-jp-phase-two-completed",
      default: false
    )
    /// User picked DSE name for normal mode
    public static let userPickedDSEName = Option<String?>(
      key: "search.user-picked-dse-name",
      default: nil
    )
    /// User picked DSE name for private mode
    public static let userPickedPrivateDSEName = Option<String?>(
      key: "search.user-picked-private-dse-name",
      default: nil
    )
    /// Ordered quick search item IDs. `nil` until migrated from `orderedEngines`.
    static let quickSearchOrder = Option<[String]?>(key: "quick-search.order", default: nil)
    /// Quick search item IDs the user has turned off.
    static let quickSearchDisabled = Option<[String]?>(key: "quick-search.disabled", default: nil)
  }

  final public class BraveSearch {
    /// The app launch date after brave search promotion
    public static let braveSearchPromotionLaunchDate = Option<Date?>(
      key: "brave-search.promo-launch-date",
      default: nil
    )
    /// Whether or not  user interacted with brave search promotion
    /// User tapping on maybe later on promotion onboarding does NOT count as dismissed.
    /// Next session after clicking 'maybe later' dismiss will be shown to user
    public static let braveSearchPromotionCompletionState = Option<Int>(
      key: "brave-search.promo-completion-state",
      default: BraveSearchPromotionState.undetermined.rawValue
    )
    /// Whether this install is eligible for the Brave Search verticals. Captured once at first
    /// launch; the feature ships to new installs only.
    public static let braveSearchVerticalsEligible = Option<Bool>(
      key: "brave-search.brave-search-verticals-eligible",
      default: false
    )
  }

  final public class Privacy {
    public static let torEnabled = Option<Bool>(key: "privacy.tor-enabled", default: true)
    public static let disableTorAutomaticPopup = Option<Bool>(key: "privacy.tor-disable-automatic-popup", default: false)
    public static let onlyOnionInTor = Option<Bool>(key: "privacy.only-onion-in-tor", default: true)
    public static let torBridgeConfiguration = Option<String>(
      key: "privacy.tor-bridges",
      default: "{\"useBridges\":false,\"source\":\"builtIn\",\"builtIn\":\"obfs4\",\"requested\":[],\"provided\":[]}"
    )
    /// Keep each new Tor tab's website data and circuits separate.
    public static let keepTorTabsSeparate = Option<Bool>(
      key: "privacy.keep-tor-tabs-separate",
      default: true
    )
    static let lockWithPasscode = Option<Bool>(key: "privacy.lock-with-passcode", default: false)
    public static let privateBrowsingLock = Option<Bool>(
      key: "privacy.private-browsing-lock",
      default: false
    )
    /// Forces all private tabs
    public static let privateBrowsingOnly = Option<Bool>(
      key: "privacy.private-only",
      default: false
    )
    /// Whether or not private browsing tabs can be session restored (persistent private browsing)
    public static let persistentPrivateBrowsing = Option<Bool>(
      key: "privacy.private-browsing-persistence",
      default: false
    )
    /// When "Keep Private Tabs" is enabled, whether to launch in private mode and restore private tabs.
    /// Off by default; when off, browser launches in regular mode but private tabs are still restored.
    public static let rememberBrowsingMode = Option<Bool>(
      key: "privacy.remember-browsing-mode",
      default: false
    )
    /// The toggles states for clear private data screen
    static let clearPrivateDataToggles = Option<[Bool]>(
      key: "privacy.clear-data-toggles",
      default: []
    )
    /// Enables the Apple's Screen Time feature.
    public static let screenTimeEnabled = Option<Bool>(
      key: "privacy.screentime-toggle",
      default: Preferences.DebugFlag.enableScreenTimeByDefault
        ?? (AppConstants.buildChannel != .release && !ProcessInfo.processInfo.isiOSAppOnVisionOS)
    )

  }
  final public class NewTabPage {
    /// Whether bookmark image are enabled / shown
    static let backgroundImages = Option<Bool>(key: "newtabpage.background-images", default: true)

    /// The counter that indicates what background should be shown, this is used to determine when a new
    ///     sponsored image should be shown. (`1` means, first image in cycle N, should be shown).
    /// One example, if rotation is every 4 images, but sponsored image should be shown as 2nd image, then this will
    ///     be reset back to `1` after reaching `4`, and when the value is `2`, a sponsored image will be shown.
    static let backgroundRotationCounter = Option<Int>(
      key: "newtabpage.background-rotation-count",
      default: 0
    )

    /// At least one notification must show before we lock showing subsequent notifications.
    static let atleastOneNTPNotificationWasShowed = Option<Bool>(
      key: "newtabpage.one-notificaiton-showed",
      default: false
    )

    /// Whether the callout to use branded image was shown.
    static let brandedImageShowed = Option<Bool>(
      key: "newtabpage.branded-image-callout-showed",
      default: false
    )

    /// When true, a notification on new tab page will be shown that an ad grant can be claimed(if rewards and grant are available).
    /// This value is reseted on each app launch,
    /// The goal is to show the claim grant notification only once per app session if still available.
    static let attemptToShowClaimRewardsNotification =
      Option<Bool>(key: "newtabpage.show-grant-notification", default: true)

    /// Custom theme used in app. Nil if default theme is used.
    static let selectedCustomTheme =
      Option<String?>(key: "newtabpage.selected-custom-theme", default: nil)

    /// List of currently installed themes on the device.
    static let installedCustomThemes =
      Option<[String]>(key: "newtabpage.installed-custom-themes", default: [])

    /// Tells the app whether we should show Privacy Hub in new tab page view controller
    public static let showNewTabPrivacyHub =
      Option<Bool>(key: "newtabpage.show-newtab-privacyhub", default: true)

    /// First time when privacy hub hide action is tieggered user will be shown alert
    static let hidePrivacyHubAlertShown = Option<Bool>(
      key: "newtabpage.hide-privacyhub-alert",
      default: false
    )

    /// Mode to display top sites in the new tab page.
    ///
    /// The key intentionally does not match the name: 1.99.x burned
    /// `newtabpage.topsites-mode` by reordering the integer raw values of the enum stored under
    /// it while reusing the key, so values already on disk are ambiguous and are migrated here
    /// exactly once rather than reinterpreted. String raw values mean editing the `TopSitesMode`
    /// cases can never remap stored preferences again.
    public static let topSitesMode = Option<TopSitesMode>(
      key: "newtabpage.topsites-mode-v2",
      default: .favourite
    )
  }

  final public class AdblockDebug {
    /// When general blocklists were last time updated on the device.
    static let lastGeneralAdblockUpdate = Option<Date?>(
      key: "last-general-adblock-update",
      default: nil
    )
    /// When regional blocklists were last time updated on the device.
    static let lastRegionalAdblockUpdate = Option<Date?>(
      key: "last-regional-adblock-update",
      default: nil
    )
    /// When cosmetic filters CSS was last time updated on the device.
    static let lastCosmeticFiltersCSSUpdate = Option<Date?>(
      key: "last-cosmetic-filters-css-update",
      default: nil
    )
    /// When cosmetic filters Scriptlets were last time updated on the device.
    static let lastCosmeticFiltersScripletsUpdate = Option<Date?>(
      key: "last-cosmetic-filters-scriptlets-update",
      default: nil
    )
  }

  final public class PrivacyReports {
    /// Used to track whether to prompt user to enable app notifications.
    static let shouldShowNotificationPermissionCallout =
      Option<Bool>(key: "privacy-hub.show-notification-permission-callout", default: true)
    /// When disabled, no tracker data will be recorded for the Privacy Reports.
    static let captureShieldsData = Option<Bool>(
      key: "privacy-hub.capture-shields-data",
      default: true
    )
    /// When disabled, no Brave VPN alerts will be recorded for the Privacy Reports.
    static let captureVPNAlerts = Option<Bool>(key: "privacy-hub.capture-vpn-alerts", default: true)
    /// Tracker when to consolidate tracker and vpn data. By default the first consolidation happens 7 days after Privacy Reports build is installed.
    static let nextConsolidationDate =
      Option<Date?>(key: "privacy-hub.next-consolidation-date", default: nil)
    /// Determines whether to show a Privacy Reports onboarding popup on the NTP.
    public static let ntpOnboardingCompleted =
      Option<Bool>(key: "privacy-hub.onboarding-completed", default: true)
  }

  final public class WebsiteRedirects {
    static let reddit = Option<Bool>(key: "website-redirect.reddit", default: false)
    static let npr = Option<Bool>(key: "website-redirect.npr", default: false)
  }

  final public class ReaderMode {
    static let style = Option<String?>(key: "readermode.style", default: nil)
  }
}

extension Preferences {
  final public class Translate {
    /// Determines whether Brave Translate is enabled
    /// - true = Enabled
    /// - false = Disabled
    public static let translateEnabled =
      Option<Bool>(key: "brave-translate.enabled", default: true)

    /// Determines whether to show Brave Translate onboarding.
    public static let translateURLBarOnboardingCount =
      Option<Int>(key: "brave-translate.url-bar-onboarding-count", default: 0)
  }
}
