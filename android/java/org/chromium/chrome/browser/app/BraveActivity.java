/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.app;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PictureInPictureParams;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.IntentSender;
import android.content.SharedPreferences;
import android.content.SharedPreferences.OnSharedPreferenceChangeListener;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.Rect;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.text.Editable;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.annotation.MainThread;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AlertDialog;
import androidx.appcompat.widget.AppCompatEditText;
import androidx.coordinatorlayout.widget.CoordinatorLayout;
import androidx.fragment.app.FragmentManager;
import androidx.fragment.app.FragmentTransaction;
import androidx.lifecycle.LiveData;
import androidx.lifecycle.MutableLiveData;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;

import com.brave.playlist.util.ConstantUtils;
import com.brave.playlist.util.PlaylistPreferenceUtils;
import com.brave.playlist.util.PlaylistUtils;
import com.google.android.gms.tasks.Task;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.google.android.play.core.appupdate.AppUpdateInfo;
import com.google.android.play.core.appupdate.AppUpdateManager;
import com.google.android.play.core.appupdate.AppUpdateManagerFactory;
import com.google.android.play.core.install.InstallStateUpdatedListener;
import com.google.android.play.core.install.model.AppUpdateType;
import com.google.android.play.core.install.model.InstallStatus;
import com.google.android.play.core.install.model.UpdateAvailability;
import com.wireguard.android.backend.GoBackend;

import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;

import org.chromium.base.ApplicationState;
import org.chromium.base.ApplicationStatus;
import org.chromium.base.ApplicationStatus.ApplicationStateListener;
import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.BraveReflectionUtil;
import org.chromium.base.CollectionUtil;
import org.chromium.base.CommandLine;
import org.chromium.base.ContextUtils;
import org.chromium.base.IntentUtils;
import org.chromium.base.Log;
import org.chromium.base.ThreadUtils;
import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.base.task.PostTask;
import org.chromium.base.task.TaskTraits;
import org.chromium.base.ui.KeyboardUtils;
import org.chromium.brave.browser.customize_menu.CustomizeBraveMenu;
import org.chromium.brave.browser.extensions.BraveExtensionsMenuCoordinator;
import org.chromium.brave.browser.quick_search_engines.settings.QuickSearchEnginesCallback;
import org.chromium.brave.browser.quick_search_engines.settings.QuickSearchEnginesFragment;
import org.chromium.brave.browser.quick_search_engines.settings.QuickSearchEnginesModel;
import org.chromium.brave.browser.quick_search_engines.utils.QuickSearchEnginesUtil;
import org.chromium.brave.browser.quick_search_engines.views.QuickSearchEnginesViewAdapter;
import org.chromium.brave_wallet.mojom.AssetRatioService;
import org.chromium.brave_wallet.mojom.BlockchainRegistry;
import org.chromium.brave_wallet.mojom.BraveWalletService;
import org.chromium.brave_wallet.mojom.CoinType;
import org.chromium.brave_wallet.mojom.EthTxManagerProxy;
import org.chromium.brave_wallet.mojom.JsonRpcService;
import org.chromium.brave_wallet.mojom.KeyringService;
import org.chromium.brave_wallet.mojom.NetworkInfo;
import org.chromium.brave_wallet.mojom.SolanaTxManagerProxy;
import org.chromium.brave_wallet.mojom.TxService;
import org.chromium.build.annotations.MonotonicNonNull;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.BraveAdFreeCalloutDialogFragment;
import org.chromium.chrome.browser.BraveConstants;
import org.chromium.chrome.browser.BraveHelper;
import org.chromium.chrome.browser.BraveIntentHandler;
import org.chromium.chrome.browser.BraveRelaunchUtils;
import org.chromium.chrome.browser.BraveRewardsHelper;
import org.chromium.chrome.browser.BraveSyncWorker;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.DormantUsersEngagementDialogFragment;
import org.chromium.chrome.browser.IntentHandler;
import org.chromium.chrome.browser.InternetConnection;
import org.chromium.chrome.browser.LaunchIntentDispatcher;
import org.chromium.chrome.browser.OpenYtInBraveDialogFragment;
import org.chromium.chrome.browser.app.domain.DappsModel;
import org.chromium.chrome.browser.app.domain.WalletModel;
import org.chromium.chrome.browser.app.tabwindow.TabWindowManagerSingleton;
import org.chromium.chrome.browser.billing.InAppPurchaseWrapper;
import org.chromium.chrome.browser.billing.PurchaseModel;
import org.chromium.chrome.browser.bookmarks.TabBookmarker;
import org.chromium.chrome.browser.brave_leo.BraveLeoPrefUtils;
import org.chromium.chrome.browser.brave_leo.BraveLeoUtils;
import org.chromium.chrome.browser.brave_leo.BraveLeoVoiceRecognitionHandler;
import org.chromium.chrome.browser.brave_news.BraveNewsUtils;
import org.chromium.chrome.browser.brave_news.models.FeedItemsCard;
import org.chromium.chrome.browser.brave_origin.BraveOriginDeepLinkHandler;
import org.chromium.chrome.browser.brave_origin.BraveOriginSubscriptionPrefs;
import org.chromium.chrome.browser.brave_shields.BraveFirstPartyStorageCleanerUtils;
import org.chromium.chrome.browser.brave_shields.FirstPartyStorageCleanerAnimationFragment;
import org.chromium.chrome.browser.brave_shields.FirstPartyStorageCleanerInterface;
import org.chromium.chrome.browser.brave_stats.BraveStatsBottomSheetDialogFragment;
import org.chromium.chrome.browser.brave_stats.BraveStatsUtil;
import org.chromium.chrome.browser.browsing_data.BraveShortcutsUtils;
import org.chromium.chrome.browser.browsing_data.BrowsingDataBridge;
import org.chromium.chrome.browser.browsing_data.BrowsingDataType;
import org.chromium.chrome.browser.browsing_data.TimePeriod;
import org.chromium.chrome.browser.compositor.layouts.LayoutManagerChrome;
import org.chromium.chrome.browser.compositor.layouts.LayoutManagerImpl;
import org.chromium.chrome.browser.crypto_wallet.BlockchainRegistryFactory;
import org.chromium.chrome.browser.crypto_wallet.BraveWalletPolicy;
import org.chromium.chrome.browser.crypto_wallet.BraveWalletServiceFactory;
import org.chromium.chrome.browser.crypto_wallet.activities.AddAccountActivity;
import org.chromium.chrome.browser.crypto_wallet.activities.BraveWalletActivity;
import org.chromium.chrome.browser.crypto_wallet.activities.BraveWalletDAppsActivity;
import org.chromium.chrome.browser.crypto_wallet.model.CryptoAccountTypeInfo;
import org.chromium.chrome.browser.crypto_wallet.util.Utils;
import org.chromium.chrome.browser.customtabs.CustomTabActivity;
import org.chromium.chrome.browser.customtabs.FullScreenCustomTabActivity;
import org.chromium.chrome.browser.day_zero.DayZeroHelper;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.flags.ChromeSwitches;
import org.chromium.chrome.browser.fullscreen.BrowserControlsManager;
import org.chromium.chrome.browser.incognito.reauth.IncognitoReauthController;
import org.chromium.chrome.browser.incognito.reauth.IncognitoReauthManager;
import org.chromium.chrome.browser.informers.BraveSyncAccountDeletedInformer;
import org.chromium.chrome.browser.layouts.LayoutType;
import org.chromium.chrome.browser.lifetime.ApplicationLifetime;
import org.chromium.chrome.browser.media.BraveYouTubePictureInPictureController;
import org.chromium.chrome.browser.media.YouTubePictureInPictureHost;
import org.chromium.chrome.browser.misc_metrics.MiscAndroidMetricsConnectionErrorHandler;
import org.chromium.chrome.browser.misc_metrics.MiscAndroidMetricsFactory;
import org.chromium.chrome.browser.multiwindow.BraveMultiWindowUtils;
import org.chromium.chrome.browser.multiwindow.MultiInstanceManager;
import org.chromium.chrome.browser.multiwindow.MultiInstanceManager.PersistedInstanceType;
import org.chromium.chrome.browser.multiwindow.MultiWindowUtils;
import org.chromium.chrome.browser.notifications.permissions.NotificationPermissionController;
import org.chromium.chrome.browser.notifications.retention.RetentionNotificationUtil;
import org.chromium.chrome.browser.ntp.BraveFreshNtpHelper;
import org.chromium.chrome.browser.ntp.NewTabPageManager;
import org.chromium.chrome.browser.omaha.BraveUpdateStatusHelper;
import org.chromium.chrome.browser.onboarding.OnboardingPrefManager;
import org.chromium.chrome.browser.onboarding.v2.HighlightDialogFragment;
import org.chromium.chrome.browser.playlist.PlaylistHostActivity;
import org.chromium.chrome.browser.playlist.settings.BravePlaylistPreferences;
import org.chromium.chrome.browser.preferences.BravePref;
import org.chromium.chrome.browser.preferences.BravePrefServiceBridge;
import org.chromium.chrome.browser.preferences.ChromePreferenceKeys;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.preferences.Pref;
import org.chromium.chrome.browser.preferences.PrefServiceUtil;
import org.chromium.chrome.browser.preferences.website.BraveShieldsContentSettings;
import org.chromium.chrome.browser.prefetch.settings.PreloadPagesSettingsBridge;
import org.chromium.chrome.browser.prefetch.settings.PreloadPagesState;
import org.chromium.chrome.browser.privacy.settings.BravePrivacySettings;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.profiles.ProfileManager;
import org.chromium.chrome.browser.rate.BraveRateDialogFragment;
import org.chromium.chrome.browser.rate.RateUtils;
import org.chromium.chrome.browser.rewards.adaptive_captcha.AdaptiveCaptchaHelper;
import org.chromium.chrome.browser.safe_browsing.SafeBrowsingBridge;
import org.chromium.chrome.browser.safe_browsing.SafeBrowsingState;
import org.chromium.chrome.browser.search_engines.TemplateUrlServiceFactory;
import org.chromium.chrome.browser.set_default_browser.BraveSetDefaultBrowserUtils;
import org.chromium.chrome.browser.settings.BraveExtensionsPreferences;
import org.chromium.chrome.browser.settings.BraveNewsPreferencesV2;
import org.chromium.chrome.browser.settings.BraveSearchEngineUtils;
import org.chromium.chrome.browser.settings.BraveWalletPreferences;
import org.chromium.chrome.browser.settings.SettingsNavigationFactory;
import org.chromium.chrome.browser.settings.developer.BraveQAPreferences;
import org.chromium.chrome.browser.shields.ContentFilteringFragment;
import org.chromium.chrome.browser.shields.CreateCustomFiltersFragment;
import org.chromium.chrome.browser.site_settings.BraveWalletEthereumConnectedSites;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab.TabLaunchType;
import org.chromium.chrome.browser.tab.TabSelectionType;
import org.chromium.chrome.browser.tabbed_mode.BraveTabbedAppMenuPropertiesDelegate;
import org.chromium.chrome.browser.tabmodel.TabClosureParams;
import org.chromium.chrome.browser.tabmodel.TabList;
import org.chromium.chrome.browser.tabmodel.TabModel;
import org.chromium.chrome.browser.tabmodel.TabModelUtils;
import org.chromium.chrome.browser.tabwindow.TabWindowManager;
import org.chromium.chrome.browser.theme.BraveAccentColorBridge;
import org.chromium.chrome.browser.toolbar.BraveToolbarManager;
import org.chromium.chrome.browser.toolbar.bottom.BottomToolbarConfiguration;
import org.chromium.chrome.browser.toolbar.top.BraveToolbarLayoutImpl;
import org.chromium.chrome.browser.ui.RootUiCoordinator;
import org.chromium.chrome.browser.ui.appmenu.AppMenuPropertiesDelegate;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTask;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTaskFeatureKey;
import org.chromium.chrome.browser.ui.extensions.windowing.ExtensionWindowControllerBridge;
import org.chromium.chrome.browser.ui.extensions.windowing.ExtensionWindowControllerBridgeFactory;
import org.chromium.chrome.browser.ui.messages.snackbar.Snackbar;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager.SnackbarController;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManagerProvider;
import org.chromium.chrome.browser.util.BraveDbUtil;
import org.chromium.chrome.browser.util.KeyboardVisibilityHelper;
import org.chromium.chrome.browser.util.LiveDataUtil;
import org.chromium.chrome.browser.util.PackageUtils;
import org.chromium.chrome.browser.util.UsageMonitor;
import org.chromium.chrome.browser.vpn.BraveVpnNativeWorker;
import org.chromium.chrome.browser.vpn.BraveVpnObserver;
import org.chromium.chrome.browser.vpn.BraveVpnPolicy;
import org.chromium.chrome.browser.vpn.activities.BraveVpnProfileActivity;
import org.chromium.chrome.browser.vpn.fragments.LinkVpnSubscriptionDialogFragment;
import org.chromium.chrome.browser.vpn.timer.TimerDialogFragment;
import org.chromium.chrome.browser.vpn.utils.BraveVpnApiResponseUtils;
import org.chromium.chrome.browser.vpn.utils.BraveVpnPrefUtils;
import org.chromium.chrome.browser.vpn.utils.BraveVpnProfileUtils;
import org.chromium.chrome.browser.vpn.utils.BraveVpnUtils;
import org.chromium.chrome.browser.vpn.wireguard.WireguardConfigUtils;
import org.chromium.chrome.browser.widget.quickactionsearchandbookmark.promo.SearchWidgetPromoPanel;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetController;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetControllerProvider;
import org.chromium.components.browser_ui.settings.SettingsNavigation;
import org.chromium.components.browser_ui.util.motion.MotionEventInfo;
import org.chromium.components.embedder_support.util.UrlConstants;
import org.chromium.components.embedder_support.util.UrlUtilities;
import org.chromium.components.omnibox.AutocompleteRequestType;
import org.chromium.components.omnibox.OmniboxFocusReason;
import org.chromium.components.prefs.PrefChangeRegistrar;
import org.chromium.components.prefs.PrefChangeRegistrar.PrefObserver;
import org.chromium.components.safe_browsing.BraveSafeBrowsingApiHandler;
import org.chromium.components.search_engines.TemplateUrl;
import org.chromium.components.search_engines.TemplateUrlService;
import org.chromium.components.user_prefs.UserPrefs;
import org.chromium.content_public.browser.LoadUrlParams;
import org.chromium.content_public.browser.WebContents;
import org.chromium.misc_metrics.mojom.MiscAndroidMetrics;
import org.chromium.mojo.bindings.ConnectionErrorHandler;
import org.chromium.mojo.system.MojoException;
import org.chromium.ui.base.ActivityWindowAndroid;
import org.chromium.ui.widget.Toast;
import org.chromium.url.GURL;

import java.util.Arrays;
import java.util.Calendar;
import java.util.Date;
import java.util.EnumSet;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.CopyOnWriteArrayList;

/** Brave's extension for ChromeActivity */
@JNINamespace("chrome::android")
@SuppressWarnings("UseSharedPreferencesManagerFromChromeCheck")
public abstract class BraveActivity extends ChromeActivity
        implements BrowsingDataBridge.OnClearBrowsingDataListener,
                BraveVpnObserver,
                ConnectionErrorHandler,
                PrefObserver,
                BraveSafeBrowsingApiHandler.BraveSafeBrowsingApiHandlerDelegate,
                MiscAndroidMetricsConnectionErrorHandler
                        .MiscAndroidMetricsConnectionErrorHandlerDelegate,
                QuickSearchEnginesCallback,
                KeyboardVisibilityHelper.KeyboardVisibilityListener,
                OnSharedPreferenceChangeListener,
                FirstPartyStorageCleanerInterface,
                YouTubePictureInPictureHost {
    public static final String BRAVE_WALLET_HOST = "wallet";
    public static final String BRAVE_WALLET_ORIGIN = "brave://wallet/";
    public static final String BRAVE_WALLET_URL = "brave://wallet/crypto/portfolio/assets";
    public static final String BRAVE_REWARDS_SETTINGS_URL = "brave://rewards/";
    public static final String BRAVE_REWARDS_SETTINGS_WALLET_VERIFICATION_URL =
            "brave://rewards/#verify";
    public static final String BRAVE_REWARDS_WALLET_RECONNECT_URL = "brave://rewards/reconnect";
    public static final String BRAVE_REWARDS_SETTINGS_MONTHLY_URL = "brave://rewards/#monthly";
    public static final String REWARDS_AC_SETTINGS_URL = "brave://rewards/contribute";
    public static final String BRAVE_REWARDS_RESET_PAGE = "brave://rewards/#reset";
    public static final String BRAVE_AI_CHAT_URL = "chrome-untrusted://chat/tab";
    public static final String REWARDS_LEARN_MORE_URL =
            "https://brave.com/faq-rewards/#unclaimed-funds";
    public static final String BRAVE_TERMS_PAGE =
            "https://basicattentiontoken.org/user-terms-of-service/";
    public static final String BRAVE_PRIVACY_POLICY = "https://brave.com/privacy/browser/#rewards";
    public static final String OPEN_URL = "open_url";
    public static final String BRAVE_WEBCOMPAT_INFO_WIKI_URL =
            "https://github.com/brave/brave-browser/wiki/Web-compatibility-reports";
    private static final String TAG = "BraveActivity";

    private static final int DAYS_4 = 4;
    private static final int DAYS_7 = 7;

    private static final int MONTH_1 = 1;

    public static final int MAX_FAILED_CAPTCHA_ATTEMPTS = 10;

    public static final int APP_OPEN_COUNT_FOR_WIDGET_PROMO = 25;

    public static final String GOOGLE_SEARCH_ENGINE_KEYWORD = ":g";
    public static final String YOUTUBE_SEARCH_ENGINE_KEYWORD = ":yt";
    public static final String BRAVE_SEARCH_ENGINE_KEYWORD = ":br";
    public static final String BING_SEARCH_ENGINE_KEYWORD = ":b";
    public static final String STARTPAGE_SEARCH_ENGINE_KEYWORD = ":sp";

    /** Settings for sending local notification reminders. */
    public static final String CHANNEL_ID = "com.brave.browser";

    // Explicitly declare this variable to avoid build errors.
    // It will be removed in asm and parent variable will be used instead.
    private SettableMonotonicObservableSupplier<BrowserControlsManager>
            mBrowserControlsManagerSupplier;

    private static final List<String> sYandexRegions =
            Arrays.asList("AM", "AZ", "BY", "KG", "KZ", "MD", "RU", "TJ", "TM", "UZ");

    private static final int PIP_UPDATE_DELAY_MS = 500;

    // The kinds of DApps panel this window has open. Providers ask for a panel once per request
    // they queue (see EthereumProviderImpl::SignMessageInternal), and a kind that already has one
    // is not opened again.
    private final EnumSet<BraveWalletDAppsActivity.ActivityType> mOpenDAppsPanels =
            EnumSet.noneOf(BraveWalletDAppsActivity.ActivityType.class);

    private boolean mIsVerification;
    public boolean mIsDeepLink;
    private BraveWalletService mBraveWalletService;
    private KeyringService mKeyringService;
    private JsonRpcService mJsonRpcService;
    private MiscAndroidMetrics mMiscAndroidMetrics;
    @Nullable private WalletModel mWalletModel;
    private BlockchainRegistry mBlockchainRegistry;
    private TxService mTxService;
    private EthTxManagerProxy mEthTxManagerProxy;
    private SolanaTxManagerProxy mSolanaTxManagerProxy;
    private AssetRatioService mAssetRatioService;
    public boolean mLoadedFeed;
    public boolean mComesFromNewTab;
    public CopyOnWriteArrayList<FeedItemsCard> mNewsItemsFeedCards;
    private boolean mIsProcessingPendingDappsTxRequest;
    private int mLastTabId;
    private boolean mNativeInitialized;
    private boolean mSafeBrowsingFlagEnabled;
    private NewTabPageManager mNewTabPageManager;
    private UsageMonitor mUsageMonitor;
    private NotificationPermissionController mNotificationPermissionController;
    private MiscAndroidMetricsConnectionErrorHandler mMiscAndroidMetricsConnectionErrorHandler;
    private AppUpdateManager mAppUpdateManager;
    private boolean mWalletBadgeVisible;

    // Owns YouTube Picture-in-Picture session state and lifecycle.
    // Lazily created the first time a hook needs it; never null after first access.
    @MonotonicNonNull
    private BraveYouTubePictureInPictureController mYouTubePictureInPictureController;

    private View mQuickSearchEnginesView;

    private SearchWidgetPromoPanel mSearchWidgetPromoPanel;

    private ApplicationStateListener mApplicationStateListener;
    private IncognitoReauthController mIncognitoReauthController;
    // Genuine cold start vs an in-process recreation (e.g. foldable fold/unfold). Set once in
    // initializeState() and never mutated: several cold-start-only behaviors read it.
    private boolean mIsColdStart;
    // One-shot guard so the app-close shred notification fires at most once per cold start.
    private boolean mAppCloseShredTriggered;

    // Day Zero experiment variant, read in finishNativeInitialization().
    private String mDayZeroVariant;

    /** Serves as a general exception for failed attempts to get BraveActivity. */
    public static class BraveActivityNotFoundException extends Exception {
        public BraveActivityNotFoundException(String message) {
            super(message);
        }
    }

    public BraveActivity() {}

    @Override
    protected void onPostCreate() {
        super.onPostCreate();
        getYouTubePictureInPictureController().onPostCreate(getSavedInstanceState());
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        getYouTubePictureInPictureController().onSaveInstanceState(outState);
    }

    @Override
    public void onResumeWithNative() {
        super.onResumeWithNative();

        BraveActivityJni.get().restartStatsUpdater();
        if (BraveVpnUtils.isVpnFeatureSupported(BraveActivity.this)) {
            BraveVpnNativeWorker.getInstance().addObserver(this);
            BraveVpnUtils.reportBackgroundUsageP3A();
        }

        // The check on mNativeInitialized is mostly to ensure that mojo
        // services for wallet are initialized.
        // TODO(sergz): verify do we need it in that phase or not.
        if (mNativeInitialized) {
            BraveToolbarLayoutImpl layout = getBraveToolbarLayout();
            if (layout != null) {
                layout.maybeShowTermsOfServiceUpdateRequiredBadge();
                if (layout.isWalletIconVisible()) {
                    updateWalletBadgeVisibility();
                }
            }

            // If a full screen custom tab was closed and bottom controls are enabled,
            // show the bottom toolbar controls again
            if (FullScreenCustomTabActivity.sIsFullScreenCustomTabActivityClosed
                    && BottomToolbarConfiguration.isBraveBottomControlsEnabled()) {
                layout.onBottomControlsVisibilityChanged(true);
            }
            // Reset the flag tracking whether a full screen custom tab was closed
            FullScreenCustomTabActivity.sIsFullScreenCustomTabActivityClosed = false;
        }

        BraveSafeBrowsingApiHandler.getInstance()
                .setDelegate(BraveActivityJni.get().getSafeBrowsingApiKey(), this);

        // We can store a state of that flag as a browser has to be restarted
        // when the flag state is changed in any case
        mSafeBrowsingFlagEnabled =
                ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_ANDROID_SAFE_BROWSING);

        executeInitSafeBrowsing(0);

        if (!isUpstreamInAppUpdateFlowEnabled()) {
            if (mAppUpdateManager == null) {
                mAppUpdateManager = AppUpdateManagerFactory.create(BraveActivity.this);
            }
            mAppUpdateManager
                    .getAppUpdateInfo()
                    .addOnSuccessListener(
                            appUpdateInfo -> {
                                if (appUpdateInfo.installStatus() == InstallStatus.DOWNLOADED) {
                                    completeUpdateSnackbar();
                                }
                            });
        }
        // Executes Leo voice prompt if it was triggered from quick search app widget
        maybeExecuteLeoVoicePrompt();

        if (mMiscAndroidMetrics != null) {
            Intent resumeIntent = getIntent();
            if (resumeIntent != null
                    && Intent.ACTION_VIEW.equals(resumeIntent.getAction())
                    && resumeIntent.getData() != null) {
                mMiscAndroidMetrics.recordIntentUrl(resumeIntent.getData().toString());
            }
        }

        getYouTubePictureInPictureController().onResume();
        Profile profile = mTabModelProfileSupplier.get();
        if (profile != null) {
            InAppPurchaseWrapper.getInstance()
                    .maybeShowSubscriptionInAppMessages(BraveActivity.this, profile);
        }
    }

    @Override
    public void onPauseWithNative() {
        if (mUsageMonitor != null) {
            mUsageMonitor.stop();
        }
        if (BraveVpnUtils.isVpnFeatureSupported(BraveActivity.this)) {
            BraveVpnNativeWorker.getInstance().removeObserver(this);
        }
        super.onPauseWithNative();
    }

    @Override
    public boolean onMenuOrKeyboardAction(
            int id,
            boolean fromMenu,
            @Nullable Bundle menuItemData,
            @Nullable MotionEventInfo triggeringMotion) {
        final Tab currentTab = getActivityTab();
        // Handle items replaced by Brave.
        if (id == R.id.reload_menu_id) {
            setComesFromNewTab(true);
        } else if (id == R.id.preferences_id) {
            final AppMenuPropertiesDelegate delegate = createAppMenuPropertiesDelegate();
            assert delegate instanceof BraveTabbedAppMenuPropertiesDelegate;
            final BraveTabbedAppMenuPropertiesDelegate braveTabbedAppMenuPropertiesDelegate =
                    (BraveTabbedAppMenuPropertiesDelegate) delegate;

            final Bundle bundle =
                    CustomizeBraveMenu.populateBundle(
                            getResources(),
                            new Bundle(),
                            braveTabbedAppMenuPropertiesDelegate.buildMainMenuModelListWithPolicy(),
                            braveTabbedAppMenuPropertiesDelegate.buildPageActionsModelList());
            SettingsNavigation settingsNavigation =
                    SettingsNavigationFactory.createSettingsNavigation();
            // Follow upstream code and pass null as fragment to show
            // that defaults to main settings screen.
            settingsNavigation.startSettings(BraveActivity.this, null, bundle);
            return true;
        }

        if (super.onMenuOrKeyboardAction(id, fromMenu, menuItemData, triggeringMotion)) {
            return true;
        }

        // Handle items added by Brave.
        if (currentTab == null) {
            return false;
        } else if (id == R.id.exit_id) {
            exitBrave();
        } else if (id == R.id.brave_rewards_id) {
            showRewardsPage();
        } else if (id == R.id.brave_wallet_id) {
            openBraveWallet(false, false, false);
        } else if (id == R.id.brave_playlist_id) {
            openPlaylist(true);
        } else if (id == R.id.add_to_playlist_id) {
            BraveToolbarLayoutImpl layout = getBraveToolbarLayout();
            layout.addMediaToPlaylist();
        } else if (id == R.id.brave_news_id) {
            openBraveNewsSettings();
        } else if (id == R.id.request_brave_vpn_id || id == R.id.request_brave_vpn_check_id) {
            if (!InternetConnection.isNetworkAvailable(BraveActivity.this)) {
                Toast.makeText(BraveActivity.this, R.string.no_internet, Toast.LENGTH_SHORT).show();
            } else {
                if (BraveVpnProfileUtils.getInstance().isBraveVPNConnected(BraveActivity.this)) {
                    TimerDialogFragment timerDialogFragment = new TimerDialogFragment();
                    timerDialogFragment.show(getSupportFragmentManager(), TimerDialogFragment.TAG);
                } else {
                    if (BraveVpnNativeWorker.getInstance().isPurchasedUser()) {
                        BraveVpnPrefUtils.setSubscriptionPurchase(true);
                        if (WireguardConfigUtils.isConfigExist(BraveActivity.this)) {
                            BraveVpnProfileUtils.getInstance().startVpn(BraveActivity.this);
                        } else {
                            BraveVpnUtils.openBraveVpnProfileActivity(BraveActivity.this);
                        }
                    } else {
                        BraveVpnUtils.showProgressDialog(
                                BraveActivity.this,
                                getResources().getString(R.string.vpn_connect_text));
                        if (BraveVpnPrefUtils.isSubscriptionPurchase()) {
                            verifySubscription();
                        } else {
                            BraveVpnUtils.dismissProgressDialog();
                            BraveVpnUtils.openBraveVpnPlansActivity(BraveActivity.this);
                        }
                    }
                }
            }
        } else if (id == R.id.request_vpn_location_id || id == R.id.request_vpn_location_icon_id) {
            BraveVpnUtils.openVpnServerSelectionActivity(BraveActivity.this);
        } else if (id == R.id.brave_leo_id) {
            openBraveLeo();
        } else if (id == CustomizeBraveMenu.BRAVE_CUSTOMIZE_ITEM_ID) {
            final AppMenuPropertiesDelegate delegate = createAppMenuPropertiesDelegate();
            assert delegate instanceof BraveTabbedAppMenuPropertiesDelegate;
            final BraveTabbedAppMenuPropertiesDelegate braveTabbedAppMenuPropertiesDelegate =
                    (BraveTabbedAppMenuPropertiesDelegate) delegate;
            CustomizeBraveMenu.openCustomizeMenuSettings(
                    BraveActivity.this,
                    braveTabbedAppMenuPropertiesDelegate.buildMainMenuModelListWithPolicy(),
                    braveTabbedAppMenuPropertiesDelegate.buildPageActionsModelList());
        } else if (id == R.id.brave_shred_id) {
            shredData(currentTab);
        } else if (id == R.id.brave_extensions_menu_id) {
            openExtensionsMenu();
        } else {
            return false;
        }
        return true;
    }

    private void openExtensionsMenu() {
        ChromeAndroidTask task = getChromeAndroidTaskSupplier().get();
        Profile profile = getTabModelSelector().getCurrentModel().getProfile();
        ActivityWindowAndroid windowAndroid = getWindowAndroid();
        if (task == null || profile == null || windowAndroid == null) return;
        BottomSheetController bottomSheetController =
                BottomSheetControllerProvider.from(windowAndroid);
        if (bottomSheetController == null) return;

        BraveExtensionsMenuCoordinator.show(
                this,
                task,
                profile,
                windowAndroid,
                bottomSheetController,
                getTabModelSelector().getCurrentTabSupplier(),
                this::openNewOrSelectExistingTab,
                () ->
                        SettingsNavigationFactory.createSettingsNavigation()
                                .startSettings(this, BraveExtensionsPreferences.class));
    }

    // Handles only wallet related mojo failures. Don't add handlers for mojo connections that
    // are not related to wallet functionality.
    @Override
    public void onConnectionError(MojoException e) {
        cleanUpWalletNativeServices();
        initWalletNativeServices();
    }

    @Override
    protected void onDestroyInternal() {
        // If the search widget promo panel is shown, we mark its visibility
        // before the activity is destroyed and recreated (e.g when the night mode state changes).
        // The new search widget promo panel will be recreated with the new appropriate theme and
        // position.
        if (mSearchWidgetPromoPanel != null && mSearchWidgetPromoPanel.isShowing()) {
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(OnboardingPrefManager.SHOULD_SHOW_SEARCH_WIDGET_PROMO, true);
            mSearchWidgetPromoPanel.dismiss();
            mSearchWidgetPromoPanel = null;
        }

        if (mNotificationPermissionController != null) {
            NotificationPermissionController.detach(mNotificationPermissionController);
            mNotificationPermissionController = null;
        }

        // Unregister application state listener
        if (mApplicationStateListener != null) {
            ApplicationStatus.unregisterApplicationStateListener(mApplicationStateListener);
            mApplicationStateListener = null;
        }

        BraveSafeBrowsingApiHandler.getInstance().shutdownSafeBrowsing();
        if (mAppUpdateManager != null) {
            mAppUpdateManager.unregisterListener(mInstallStateUpdatedListener);
        }
        getYouTubePictureInPictureController().onDestroy();
        super.onDestroyInternal();
        cleanUpWalletNativeServices();
        cleanUpMiscAndroidMetrics();
    }

    @Override
    public void onNightModeStateChanged() {
        // A dark/light theme change recreates the activity, which while a Brave-managed YouTube PiP
        // session is active destroys the activity backing the PiP window. Let the controller decide
        // whether to defer it; it re-applies the change on PiP exit via
        // applyDeferredNightModeRecreate().
        if (getYouTubePictureInPictureController().maybeDeferNightModeRecreate()) {
            return;
        }
        super.onNightModeStateChanged();
    }

    @Override
    protected boolean isStartedUpCorrectly(Intent intent) {
        if (maybeRedirectLaunchToYouTubePictureInPictureWindow(intent)) {
            return false;
        }
        return super.isStartedUpCorrectly(intent);
    }

    /**
     * Hands a launcher tap to the window that owns a Brave YouTube Picture-in-Picture session,
     * rather than letting it open a second window holding someone else's tabs.
     *
     * <p>PiP pins the browser task, leaving the launcher nothing to resume. Where the OS reads
     * ChromeTabbedActivity as {@code singleInstancePerTask} (Samsung, via the {@code
     * android.activity.launch_mode} meta-data) it answers by creating a second task, and {@code
     * MultiInstanceManagerApi31#allocInstanceId} gives that unmapped task a different window id: a
     * stale or empty set of tabs, while the real session sits behind the PiP window.
     *
     * <p>Fronting the PiP window unpins it, and aborting this activity drops the task it would have
     * used.
     *
     * @return true if the launch was handed over and this activity should not start.
     */
    private boolean maybeRedirectLaunchToYouTubePictureInPictureWindow(Intent intent) {
        // Launcher taps only. Upstream already routes stray VIEW intents to an existing window
        // from maybeDispatchIntentInExistingActivity, and its own new window intents carry no
        // action at all (MultiWindowUtils#createNewWindowIntent), so neither reaches this.
        if (!Intent.ACTION_MAIN.equals(intent.getAction())
                || !intent.hasCategory(Intent.CATEGORY_LAUNCHER)) {
            return false;
        }

        // The bytecode rewrite re-parents only ChromeTabbedActivity onto BraveActivity, so this
        // instanceof picks out exactly the browser windows. isInPictureInPictureMode() goes first
        // because it just reads a field; the other call would build a controller for every window.
        BraveActivity pictureInPictureActivity = null;
        for (Activity activity : ApplicationStatus.getRunningActivities()) {
            if (activity == this || !(activity instanceof BraveActivity braveActivity)) {
                continue;
            }
            if (!braveActivity.isInPictureInPictureMode()
                    || !braveActivity.isYouTubePictureInPictureActive()) {
                // An ordinary window is still alive, so the launcher had something to resume
                // and this launch really is a request for another one.
                return false;
            }
            pictureInPictureActivity = braveActivity;
        }
        if (pictureInPictureActivity == null) {
            return false;
        }

        // Last, because it copies the whole shared-preference map. Only a task that never hosted
        // a window can be the one Android just made for this launch. A window being recreated or
        // restored reuses its own task and reaches here looking like a launcher tap too, since
        // IntentHandler#rewriteFromHistoryIntent swaps in a synthetic MAIN/LAUNCHER intent;
        // redirecting that would strand the user and remove the restored window's task.
        if (BraveMultiWindowUtils.isTaskMappedToInstance(ApplicationStatus.getTaskId(this))) {
            return false;
        }

        // Cannot select ourselves: this activity has no tab model selector yet, so it resolves
        // to no window id.
        final int windowId =
                TabWindowManagerSingleton.getInstance().getIdForWindow(pictureInPictureActivity);
        if (windowId == TabWindowManager.INVALID_WINDOW_ID) {
            return false;
        }
        return MultiWindowUtils.launchIntentInInstance(intent, windowId);
    }

    @Override
    public void onPictureInPictureModeChanged(boolean inPicture, Configuration newConfig) {
        super.onPictureInPictureModeChanged(inPicture, newConfig);
        BraveYouTubePictureInPictureController controller = getYouTubePictureInPictureController();
        if (inPicture) {
            if (controller.onEnterPictureInPictureMode()) {
                // Adopting the same workaround adopted upstream, to check the full implementation
                // see FullscreenVideoPictureInPictureController class.
                // Post a delayed handler to update the Pip status, once things have had some
                // time to settle. When switching into fullscreen mode sometimes the transition is
                // called before relayout has happened, causing the source rectangle for the Pip
                // transition to be wrong. This causes the Pip window to look like it moves to the
                // wrong part of the screen and partially clipped before snapping to its normal
                // place.
                PostTask.postDelayedTask(
                        TaskTraits.UI_BEST_EFFORT,
                        () -> {
                            try {
                                setPictureInPictureParams(
                                        new PictureInPictureParams.Builder().build());
                            } catch (Exception e) {
                                Log.e(TAG, "Error setting PiP params", e);
                            }
                        },
                        PIP_UPDATE_DELAY_MS);
            }
        } else {
            controller.onExitPictureInPictureMode();
        }
    }

    /**
     * Gets Wallet model for Brave activity. It may be {@code null} if native initialization has not
     * completed yet.
     */
    @Nullable
    public WalletModel getWalletModel() {
        return mWalletModel;
    }

    private void setWalletBadgeVisibility(boolean visible) {
        mWalletBadgeVisible = visible;
        BraveToolbarLayoutImpl layout = getBraveToolbarLayout();
        layout.updateWalletBadgeVisibility(visible);
    }

    private void maybeShowPendingTransactions() {
        if (mWalletModel != null) {
            // Trigger observer to refresh the transactions and process any pending request.
            mWalletModel.getCryptoModel().refreshTransactions();
        }
    }

    private void maybeShowSignSolTransactionsRequestLayout(
            @NonNull final Runnable openWalletPanelRunnable) {
        assert mBraveWalletService != null;
        mBraveWalletService.getPendingSignSolTransactionsRequests(
                requests -> {
                    if (requests != null && requests.length != 0) {
                        openBraveWalletDAppsActivity(
                                BraveWalletDAppsActivity.ActivityType.SIGN_SOL_TRANSACTIONS);
                        return;
                    }
                    maybeShowSignMessageErrorsLayout(openWalletPanelRunnable);
                });
    }

    private void maybeShowSignMessageErrorsLayout(@NonNull final Runnable openWalletPanelRunnable) {
        assert mBraveWalletService != null;
        mBraveWalletService.getPendingSignMessageErrors(
                errors -> {
                    if (errors != null && errors.length != 0) {
                        openBraveWalletDAppsActivity(
                                BraveWalletDAppsActivity.ActivityType.SIGN_MESSAGE_ERROR);
                        return;
                    }
                    maybeShowSignMessageRequestLayout(openWalletPanelRunnable);
                });
    }

    private void maybeShowSignMessageRequestLayout(
            @NonNull final Runnable openWalletPanelRunnable) {
        assert mBraveWalletService != null;
        mBraveWalletService.getPendingSignMessageRequests(
                requests -> {
                    if (requests != null && requests.length != 0) {
                        openBraveWalletDAppsActivity(DappsModel.getSignMessagePanel(requests[0]));
                        return;
                    }
                    maybeShowChainRequestLayout(openWalletPanelRunnable);
                });
    }

    private void maybeShowChainRequestLayout(@NonNull final Runnable openWalletPanelRunnable) {
        assert mJsonRpcService != null;
        mJsonRpcService.getPendingAddChainRequests(
                networks -> {
                    if (networks != null && networks.length != 0) {
                        openBraveWalletDAppsActivity(
                                BraveWalletDAppsActivity.ActivityType.ADD_ETHEREUM_CHAIN);

                        return;
                    }
                    maybeShowSwitchChainRequestLayout(openWalletPanelRunnable);
                });
    }

    private void maybeShowSwitchChainRequestLayout(
            @NonNull final Runnable openWalletPanelRunnable) {
        assert mJsonRpcService != null;
        mJsonRpcService.getPendingSwitchChainRequests(
                requests -> {
                    if (requests != null && requests.length != 0) {
                        openBraveWalletDAppsActivity(
                                BraveWalletDAppsActivity.ActivityType.SWITCH_ETHEREUM_CHAIN);

                        return;
                    }
                    maybeShowAddSuggestTokenRequestLayout(openWalletPanelRunnable);
                });
    }

    private void maybeShowAddSuggestTokenRequestLayout(
            @NonNull final Runnable openWalletPanelRunnable) {
        assert mBraveWalletService != null;
        mBraveWalletService.getPendingAddSuggestTokenRequests(
                requests -> {
                    if (requests != null && requests.length != 0) {
                        openBraveWalletDAppsActivity(
                                BraveWalletDAppsActivity.ActivityType.ADD_TOKEN);

                        return;
                    }
                    openWalletPanelRunnable.run();
                });
    }

    public void dismissWalletPanelOrDialog() {
        BraveToolbarLayoutImpl layout = getBraveToolbarLayout();
        layout.dismissWalletPanelOrDialog();
    }

    public void showWalletPanel(final boolean ignoreWeb3NotificationPreference) {
        showWalletPanel(true, ignoreWeb3NotificationPreference);
    }

    public void showWalletPanel(
            final boolean showPendingTransactions, final boolean ignoreWeb3NotificationPreference) {
        // Don't show wallet panel if disabled by policy or services not initialized
        if (mKeyringService == null) {
            return;
        }
        final BraveToolbarLayoutImpl layout = getBraveToolbarLayout();
        layout.showWalletIcon(true);
        if (!ignoreWeb3NotificationPreference
                && !BraveWalletPreferences.getPrefWeb3NotificationsEnabled()) {
            return;
        }
        mKeyringService.isLocked(
                locked -> {
                    if (locked) {
                        if (showPendingTransactions) {
                            layout.showWalletPanel();
                        }
                        return;
                    }
                    mKeyringService.hasPendingUnlockRequest(
                            pending -> {
                                if (pending) {
                                    layout.showWalletPanel();
                                    return;
                                }
                                // Create a runnable that opens the Wallet
                                // if the pending requests reach the end of the chain
                                // without returning earlier.
                                final Runnable openWalletPanelRunnable =
                                        () -> {
                                            if (showPendingTransactions && mWalletBadgeVisible) {
                                                maybeShowPendingTransactions();
                                            } else {
                                                getBraveToolbarLayout().showWalletPanel();
                                            }
                                        };
                                maybeShowSignSolTransactionsRequestLayout(openWalletPanelRunnable);
                            });
                });
    }

    public void walletInteractionDetected(WebContents webContents) {
        Tab tab = getActivityTab();
        if (tab == null
                || !webContents.getLastCommittedUrl().equals(
                        tab.getWebContents().getLastCommittedUrl())) {
            return;
        }
        BraveToolbarLayoutImpl layout = getBraveToolbarLayout();
        layout.showWalletIcon(true);
        updateWalletBadgeVisibility();
    }

    public void showAccountCreation(@CoinType.EnumType int coinType) {
        if (mWalletModel != null) {
            mWalletModel.getDappsModel().addAccountCreationRequest(coinType);
        }
    }

    private void updateWalletBadgeVisibility() {
        if (mWalletModel != null) {
            mWalletModel.getDappsModel().updateWalletBadgeVisibility();
        }
    }

    private void verifySubscription() {
        MutableLiveData<PurchaseModel> _activePurchases = new MutableLiveData<>();
        LiveData<PurchaseModel> activePurchases = _activePurchases;
        InAppPurchaseWrapper.getInstance()
                .queryPurchases(_activePurchases, InAppPurchaseWrapper.SubscriptionProduct.VPN);
        LiveDataUtil.observeOnce(
                activePurchases,
                activePurchaseModel -> {
                    if (activePurchaseModel != null) {
                        BraveVpnNativeWorker.getInstance()
                                .verifyPurchaseToken(
                                        activePurchaseModel.getPurchaseToken(),
                                        activePurchaseModel.getProductId(),
                                        BraveVpnUtils.SUBSCRIPTION_PARAM_TEXT,
                                        getPackageName());
                    } else {
                        BraveVpnApiResponseUtils.queryPurchaseFailed(BraveActivity.this);
                        if (!mIsVerification) {
                            BraveVpnUtils.openBraveVpnPlansActivity(BraveActivity.this);
                        }
                    }
                });
    }

    @Override
    public boolean onOptionsItemSelected(
            int itemId, @Nullable Bundle menuItemData, @Nullable MotionEventInfo triggeringMotion) {
        if (itemId == R.id.new_tab_menu_id) {
            LayoutManagerChrome layoutManager =
                    (LayoutManagerChrome)
                            BraveReflectionUtil.getField(
                                    ChromeTabbedActivity.class, "mLayoutManager", this);
            if (layoutManager != null
                    && layoutManager.getHubLayoutForTesting() != null
                    && !layoutManager.getHubLayoutForTesting().isActive()
                    && mMiscAndroidMetrics != null) {
                mMiscAndroidMetrics.recordAppMenuNewTab();
            }
        } else if (itemId == R.id.home_menu_id) {
            if (getToolbarManager() instanceof BraveToolbarManager) {
                ((BraveToolbarManager) getToolbarManager()).openHomepage();
            }
        }
        return super.onOptionsItemSelected(itemId, menuItemData, triggeringMotion);
    }

    @Override
    public void onVerifyPurchaseToken(
            String jsonResponse, String purchaseToken, String productId, boolean isSuccess) {
        if (isSuccess) {
            Long purchaseExpiry = BraveVpnUtils.getPurchaseExpiryDate(jsonResponse);
            int paymentState = BraveVpnUtils.getPaymentState(jsonResponse);
            if (purchaseExpiry > 0 && purchaseExpiry >= System.currentTimeMillis()) {
                BraveVpnPrefUtils.setPurchaseToken(purchaseToken);
                BraveVpnPrefUtils.setProductId(productId);
                BraveVpnPrefUtils.setPurchaseExpiry(purchaseExpiry);
                BraveVpnPrefUtils.setSubscriptionPurchase(true);
                BraveVpnPrefUtils.setPaymentState(paymentState);
                if (BraveVpnPrefUtils.isResetConfiguration()) {
                    BraveVpnUtils.dismissProgressDialog();
                    BraveVpnUtils.openBraveVpnProfileActivity(BraveActivity.this);
                } else {
                    if (!mIsVerification) {
                        checkForVpn();
                    } else {
                        mIsVerification = false;
                        if (BraveVpnProfileUtils.getInstance().isBraveVPNConnected(
                                    BraveActivity.this)
                                && !TextUtils.isEmpty(BraveVpnPrefUtils.getHostname())
                                && !TextUtils.isEmpty(BraveVpnPrefUtils.getClientId())
                                && !TextUtils.isEmpty(BraveVpnPrefUtils.getSubscriberCredential())
                                && !TextUtils.isEmpty(BraveVpnPrefUtils.getApiAuthToken())) {
                            BraveVpnNativeWorker.getInstance().verifyCredentials(
                                    BraveVpnPrefUtils.getHostname(),
                                    BraveVpnPrefUtils.getClientId(),
                                    BraveVpnPrefUtils.getSubscriberCredential(),
                                    BraveVpnPrefUtils.getApiAuthToken());
                        }
                    }
                    BraveVpnUtils.dismissProgressDialog();
                }
            } else {
                BraveVpnApiResponseUtils.queryPurchaseFailed(BraveActivity.this);
                if (!mIsVerification) {
                    BraveVpnUtils.openBraveVpnPlansActivity(BraveActivity.this);
                }
                mIsVerification = false;
            }
        } else {
            BraveVpnApiResponseUtils.queryPurchaseFailed(BraveActivity.this);
            if (!mIsVerification) {
                BraveVpnUtils.openBraveVpnPlansActivity(BraveActivity.this);
            }
            mIsVerification = false;
        }
    };

    private void checkForVpn() {
        BraveVpnNativeWorker.getInstance().reportForegroundP3A();
        new Thread() {
            @Override
            public void run() {
                Intent intent = GoBackend.VpnService.prepare(BraveActivity.this);
                if (intent != null
                        || !WireguardConfigUtils.isConfigExist(getApplicationContext())) {
                    BraveVpnUtils.dismissProgressDialog();
                    BraveVpnUtils.openBraveVpnProfileActivity(BraveActivity.this);
                    return;
                }
                BraveVpnProfileUtils.getInstance().startVpn(BraveActivity.this);
            }
        }.start();
    }

    @Override
    public void onVerifyCredentials(String jsonVerifyCredentials, boolean isSuccess) {
        if (!isSuccess) {
            if (BraveVpnProfileUtils.getInstance().isBraveVPNConnected(BraveActivity.this)) {
                BraveVpnProfileUtils.getInstance().stopVpn(BraveActivity.this);
            }
            Intent braveVpnProfileIntent =
                    new Intent(BraveActivity.this, BraveVpnProfileActivity.class);
            braveVpnProfileIntent.setFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP);
            braveVpnProfileIntent.putExtra(BraveVpnUtils.VERIFY_CREDENTIALS_FAILED, true);
            braveVpnProfileIntent.setAction(Intent.ACTION_VIEW);
            startActivity(braveVpnProfileIntent);
        }
    }

    @Override
    public void initializeState() {
        Intent intent = getIntent();
        boolean isOriginPromoDeepLink = BraveOriginDeepLinkHandler.consumeFromIntent(intent);
        if (BraveFreshNtpHelper.isEnabled()) {
            setForegroundSessionEndsTriggered();
        }
        super.initializeState();
        if (isOriginPromoDeepLink) {
            mIsDeepLink = true;
            BraveOriginDeepLinkHandler.open(this);
        }
        // Null savedInstanceState = real cold start; non-null = in-process recreation such as
        // a fold/unfold. The app-exit behaviors below must run only on a real cold start,
        // otherwise folding/unfolding wipes the live session.
        mIsColdStart = getSavedInstanceState() == null;
        if (isNoRestoreState() && mIsColdStart) {
            CommandLine.getInstance().appendSwitch(ChromeSwitches.NO_RESTORE_STATE);
        }

        setLoadedFeed(false);
        setComesFromNewTab(false);
        setNewsItemsFeedCards(null);
        BraveSearchEngineUtils.initializeBraveSearchEngineStates(getTabModelSelector());
        if (intent != null
                && intent.getBooleanExtra(BraveWalletActivity.RESTART_WALLET_ACTIVITY, false)) {
            openBraveWallet(
                    false,
                    intent.getBooleanExtra(
                            BraveWalletActivity.RESTART_WALLET_ACTIVITY_SETUP, false),
                    intent.getBooleanExtra(
                            BraveWalletActivity.RESTART_WALLET_ACTIVITY_RESTORE, false));
        }
    }

    public int getLastTabId() {
        return mLastTabId;
    }

    public void setLastTabId(int lastTabId) {
        this.mLastTabId = lastTabId;
    }

    public boolean isLoadedFeed() {
        return mLoadedFeed;
    }

    public void setLoadedFeed(boolean loadedFeed) {
        this.mLoadedFeed = loadedFeed;
    }

    public CopyOnWriteArrayList<FeedItemsCard> getNewsItemsFeedCards() {
        return mNewsItemsFeedCards;
    }

    public void setNewsItemsFeedCards(CopyOnWriteArrayList<FeedItemsCard> newsItemsFeedCards) {
        this.mNewsItemsFeedCards = newsItemsFeedCards;
    }

    public void setComesFromNewTab(boolean comesFromNewTab) {
        this.mComesFromNewTab = comesFromNewTab;
    }

    public boolean isComesFromNewTab() {
        return mComesFromNewTab;
    }

    @Override
    public void onBrowsingDataCleared() {}

    @Override
    public void onResume() {
        super.onResume();
        mIsProcessingPendingDappsTxRequest = false;

        PostTask.postTask(
                TaskTraits.BEST_EFFORT_MAY_BLOCK, () -> { BraveStatsUtil.removeShareStatsFile(); });

        // We need to enable widget promo for later release
        /* int appOpenCountForWidgetPromo = SharedPreferencesManager.getInstance().readInt(
                BravePreferenceKeys.BRAVE_APP_OPEN_COUNT_FOR_WIDGET_PROMO);
        if (appOpenCountForWidgetPromo < APP_OPEN_COUNT_FOR_WIDGET_PROMO) {
            SharedPreferencesManager.getInstance().writeInt(
                    BravePreferenceKeys.BRAVE_APP_OPEN_COUNT_FOR_WIDGET_PROMO,
                    appOpenCountForWidgetPromo + 1);
        } */
        if (mUsageMonitor != null) {
            mUsageMonitor.start();
        }
    }

    @Override
    public void performPostInflationStartup() {
        super.performPostInflationStartup();

        createNotificationChannel();
    }

    @Override
    public void onStartWithNative() {
        // Register application state listener to detect foreground session end
        if (BraveFreshNtpHelper.isEnabled() && mApplicationStateListener == null) {
            mApplicationStateListener = this::onApplicationStateChange;
            ApplicationStatus.registerApplicationStateListener(mApplicationStateListener);
        }

        super.onStartWithNative();
    }

    /**
     * Called when the application state changes. Similar to ChromeActivitySessionTracker, this
     * detects when the foreground session ends (when all activities are stopped).
     */
    private void onApplicationStateChange(@ApplicationState int newState) {
        if (newState == ApplicationState.HAS_STOPPED_ACTIVITIES) {
            onForegroundSessionEnds();
        }
    }

    /**
     * Marks that the foreground session ends has been triggered. Called when the activity
     * initializes state or when the foreground session ends.
     */
    private void setForegroundSessionEndsTriggered() {
        // Note that the preference is reset to false when the app is foregrounded inside
        // BraveReturnToChromeUtil.shouldShowNtpAsHomeSurfaceAtStartup() in case of always
        // New Tab option is selected.
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_FOREGROUND_SESSION_ENDS_TRIGGERED, true);
    }

    /**
     * Called when the foreground session ends (when all activities are stopped). Similar to
     * ChromeActivitySessionTracker#onForegroundSessionEnd().
     */
    protected void onForegroundSessionEnds() {
        setForegroundSessionEndsTriggered();
    }

    @Override
    protected void initializeStartupMetrics() {
        super.initializeStartupMetrics();

        // Disable FRE for arm64 builds where ChromeActivity is the one that
        // triggers FRE instead of ChromeLauncherActivity on arm32 build.
        BraveHelper.disableFREDRP();
    }

    @Override
    public void onPreferenceChange() {
        String captchaID =
                UserPrefs.get(ProfileManager.getLastUsedRegularProfile())
                        .getString(BravePref.SCHEDULED_CAPTCHA_ID);
        String paymentID =
                UserPrefs.get(ProfileManager.getLastUsedRegularProfile())
                        .getString(BravePref.SCHEDULED_CAPTCHA_PAYMENT_ID);
        if (BraveQAPreferences.shouldVlogRewards()) {
            Log.e(
                    AdaptiveCaptchaHelper.TAG,
                    "captchaID : " + captchaID + " Payment ID : " + paymentID);
        }
        maybeSolveAdaptiveCaptcha();
    }

    @Override
    public void turnSafeBrowsingOff() {
        SafeBrowsingBridge safeBrowsingBridge = new SafeBrowsingBridge(getCurrentProfile());
        safeBrowsingBridge.setSafeBrowsingState(SafeBrowsingState.NO_SAFE_BROWSING);
    }

    // Shows SafeBrowsing errors if the switch in Developer Options is on
    @Override
    public void maybeShowSafeBrowsingError(String error) {
        if (ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_SAFE_BROWSING_ERRORS, false)) {
            Toast.makeText(BraveActivity.this, error, Toast.LENGTH_LONG).show();
        }
    }

    @Override
    public boolean isSafeBrowsingEnabled() {
        return mSafeBrowsingFlagEnabled;
    }

    @Override
    public Activity getActivity() {
        return this;
    }

    public void maybeSolveAdaptiveCaptcha() {
        String captchaID =
                UserPrefs.get(ProfileManager.getLastUsedRegularProfile())
                        .getString(BravePref.SCHEDULED_CAPTCHA_ID);
        String paymentID =
                UserPrefs.get(ProfileManager.getLastUsedRegularProfile())
                        .getString(BravePref.SCHEDULED_CAPTCHA_PAYMENT_ID);
        if (!TextUtils.isEmpty(captchaID) && !TextUtils.isEmpty(paymentID)) {
            AdaptiveCaptchaHelper.startAttestation(captchaID, paymentID);
        }
    }

    @Override
    public void finishNativeInitialization() {
        // Before super, so the accent is in place before restored tabs (e.g. WebUI pages loading
        // chrome://theme/colors.css) start loading.
        BraveAccentColorBridge.update(this);

        super.finishNativeInitialization();

        boolean isFirstInstall = PackageUtils.isFirstInstall(this);

        String countryCode = Locale.getDefault().getCountry();

        BraveVpnNativeWorker.getInstance().reloadPurchasedState();

        BraveHelper.maybeMigrateSettings();

        PrefChangeRegistrar mPrefChangeRegistrar = PrefServiceUtil.createFor(getCurrentProfile());
        mPrefChangeRegistrar.addObserver(BravePref.SCHEDULED_CAPTCHA_ID, this);

        if (UserPrefs.get(ProfileManager.getLastUsedRegularProfile())
                        .getInteger(BravePref.SCHEDULED_CAPTCHA_FAILED_ATTEMPTS)
                >= MAX_FAILED_CAPTCHA_ATTEMPTS) {
            UserPrefs.get(ProfileManager.getLastUsedRegularProfile())
                    .setBoolean(BravePref.SCHEDULED_CAPTCHA_PAUSED, true);
        }

        if (BraveQAPreferences.shouldVlogRewards()) {
            Log.e(
                    AdaptiveCaptchaHelper.TAG,
                    "Failed attempts : "
                            + UserPrefs.get(ProfileManager.getLastUsedRegularProfile())
                                    .getInteger(BravePref.SCHEDULED_CAPTCHA_FAILED_ATTEMPTS));
        }
        if (!UserPrefs.get(ProfileManager.getLastUsedRegularProfile())
                .getBoolean(BravePref.SCHEDULED_CAPTCHA_PAUSED)) {
            maybeSolveAdaptiveCaptcha();
        }

        if (ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_DOUBLE_RESTART, false)) {
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(BravePreferenceKeys.BRAVE_DOUBLE_RESTART, false);
            BraveRelaunchUtils.restart();
            return;
        }

        // Make sure this option is disabled
        if (PreloadPagesSettingsBridge.getState(getCurrentProfile())
                != PreloadPagesState.NO_PRELOADING) {
            PreloadPagesSettingsBridge.setState(
                    getCurrentProfile(), PreloadPagesState.NO_PRELOADING);
        }

        if (BraveRewardsHelper.hasRewardsEnvChange()) {
            BravePrefServiceBridge.getInstance().resetPromotionLastFetchStamp();
            BraveRewardsHelper.setRewardsEnvChange(false);
        }

        int appOpenCount =
                ChromeSharedPreferences.getInstance()
                        .readInt(BravePreferenceKeys.BRAVE_APP_OPEN_COUNT);
        ChromeSharedPreferences.getInstance()
                .writeInt(BravePreferenceKeys.BRAVE_APP_OPEN_COUNT, appOpenCount + 1);

        if (isFirstInstall && appOpenCount == 0) {
            checkForYandexSE();
            enableSearchSuggestions();
            setBraveAsDefaultPrivateMode();
        }

        if (!isFirstInstall
                && countryCode.equals(BraveConstants.JAPAN_COUNTRY_CODE)
                && !ChromeSharedPreferences.getInstance()
                        .readBoolean(
                                BravePreferenceKeys.BRAVE_DEFAULT_SEARCH_ENGINE_MIGRATED_JP,
                                false)) {
            applyChangesForYahooJp();
        }

        BraveSetDefaultBrowserUtils.checkForBraveSetDefaultBrowser(
                appOpenCount, BraveActivity.this);

        Context app = ContextUtils.getApplicationContext();
        if (null != app
                && BraveReflectionUtil.equalTypes(this.getClass(), ChromeTabbedActivity.class)) {
            // Trigger BraveSyncWorker CTOR to make migration from sync v1 if sync is enabled
            BraveSyncWorker.get();
        }

        initMiscAndroidMetrics();
        checkForNotificationData();
        mDayZeroVariant = getDayZeroVariant();

        if (RateUtils.getInstance().isLastSessionShown()) {
            RateUtils.getInstance().setPrefNextRateDate();
            RateUtils.getInstance().setLastSessionShown(false);
        }

        if (!RateUtils.getInstance().getPrefRateEnabled()) {
            RateUtils.getInstance().setPrefRateEnabled(true);
            RateUtils.getInstance().setPrefNextRateDate();
        }
        RateUtils.getInstance().setTodayDate();

        if (RateUtils.getInstance().shouldShowRateDialog(this)) {
            showBraveRateDialog();
            RateUtils.getInstance().setLastSessionShown(true);
        }

        // TODO commenting out below code as we may use it in next release

        // if (PackageUtils.isFirstInstall(this)
        //         &&
        //
        // SharedPreferencesManager.getInstance().readInt(BravePreferenceKeys.BRAVE_APP_OPEN_COUNT)
        //         == 1) {
        //     Calendar calender = Calendar.getInstance();
        //     calender.setTime(new Date());
        //     calender.add(Calendar.DATE, DAYS_4);
        //     OnboardingPrefManager.getInstance().setNextOnboardingDate(
        //         calender.getTimeInMillis());
        // }

        // OnboardingActivity onboardingActivity = null;
        // for (Activity ref : ApplicationStatus.getRunningActivities()) {
        //     if (!(ref instanceof OnboardingActivity)) continue;

        //     onboardingActivity = (OnboardingActivity) ref;
        // }

        // if (onboardingActivity == null
        //         && OnboardingPrefManager.getInstance().showOnboardingForSkip(this)) {
        //     OnboardingPrefManager.getInstance().showOnboarding(this);
        //     OnboardingPrefManager.getInstance().setOnboardingShownForSkip(true);
        // }

        BraveSyncAccountDeletedInformer.show();

        if (!OnboardingPrefManager.getInstance().isOneTimeNotificationStarted() && isFirstInstall) {
            RetentionNotificationUtil.scheduleNotification(this, RetentionNotificationUtil.HOUR_3);
            RetentionNotificationUtil.scheduleNotification(this, RetentionNotificationUtil.HOUR_24);
            RetentionNotificationUtil.scheduleNotification(this, RetentionNotificationUtil.DAY_6);
            RetentionNotificationUtil.scheduleNotification(this, RetentionNotificationUtil.DAY_10);
            RetentionNotificationUtil.scheduleNotification(this, RetentionNotificationUtil.DAY_30);
            RetentionNotificationUtil.scheduleNotification(this, RetentionNotificationUtil.DAY_35);
            OnboardingPrefManager.getInstance().setOneTimeNotificationStarted(true);
        }

        if (isFirstInstall
                && ChromeSharedPreferences.getInstance()
                                .readInt(BravePreferenceKeys.BRAVE_APP_OPEN_COUNT)
                        == 1) {
            Calendar calender = Calendar.getInstance();
            calender.setTime(new Date());
            calender.add(Calendar.DATE, DAYS_4);
            BraveRewardsHelper.setNextRewardsOnboardingModalDate(calender.getTimeInMillis());
        }

        checkFingerPrintingOnUpgrade(isFirstInstall);
        checkForVpnCallout();

        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_VPN_LINK_SUBSCRIPTION_ANDROID_UI)
                && BraveVpnPrefUtils.isSubscriptionPurchase()
                && !BraveVpnPrefUtils.isLinkSubscriptionDialogShown()
                && !BraveVpnPolicy.isDisabledByPolicy(mTabModelProfileSupplier.get())) {
            showLinkVpnSubscriptionDialog();
        }
        Profile profile = mTabModelProfileSupplier.get();
        if (profile != null && ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_ORIGIN)) {
            if (BraveOriginSubscriptionPrefs.getIsSubscriptionActive(profile)) {
                // The subscription is active locally (Google Play purchase). If a prior session
                // was killed mid-fetch (order ID never written), restart the credential fetch so
                // the user isn't left permanently stuck on the "Disabling features" spinner.
                BraveOriginSubscriptionPrefs.resumeCredentialFetchIfNeeded(profile);
            }
            // Refresh the cached Skus credential summary so sync "is Origin active" readers
            // (promo/engagement gates) see up-to-date status. Local-first; only hits the backend
            // when credentials are past their expiry window. The fresh result also decides whether
            // to restore a Google Play purchase: only query Google Play when there is no local
            // Play purchase AND no Origin SKU credentials, so a subscription purchased on desktop
            // and linked to this account is never overridden by an unrelated account-wide Play
            // purchase. Using the fresh result (not the cache) keeps this correct even on the very
            // first restart right after linking.
            BraveOriginSubscriptionPrefs.requestCredentialSummary(
                    profile,
                    (isActive) -> {
                        // The summary request is asynchronous, so the profile captured above may
                        // already be destroyed by the time this runs.
                        if (BraveOriginSubscriptionPrefs.isProfileUsable(profile)
                                && !BraveOriginSubscriptionPrefs.getIsSubscriptionActive(profile)
                                && !isActive) {
                            BraveOriginSubscriptionPrefs.verifyPurchase(profile);
                        }
                    });
        }
        if (isFirstInstall
                && (OnboardingPrefManager.getInstance().isDormantUsersEngagementEnabled()
                        || getPackageName().equals(BraveConstants.BRAVE_PRODUCTION_PACKAGE_NAME))) {
            OnboardingPrefManager.getInstance().setDormantUsersPrefs();
            if (!OnboardingPrefManager.getInstance().isDormantUsersNotificationsStarted()) {
                RetentionNotificationUtil.scheduleDormantUsersNotifications(this);
                OnboardingPrefManager.getInstance().setDormantUsersNotificationsStarted(true);
            }
        }
        initWalletNativeServices();

        mNativeInitialized = true;

        if (countryCode.equals(BraveConstants.INDIA_COUNTRY_CODE)
                && ChromeSharedPreferences.getInstance()
                        .readBoolean(BravePreferenceKeys.BRAVE_AD_FREE_CALLOUT_DIALOG, true)
                && getActivityTab() != null
                && getActivityTab().getUrl().getSpec() != null
                && UrlUtilities.isNtpUrl(getActivityTab().getUrl().getSpec())
                && (ChromeSharedPreferences.getInstance()
                                .readBoolean(BravePreferenceKeys.BRAVE_OPENED_YOUTUBE, false)
                        || ChromeSharedPreferences.getInstance()
                                        .readInt(BravePreferenceKeys.BRAVE_APP_OPEN_COUNT)
                                >= 7)
                && !BraveOriginSubscriptionPrefs.getIsCredentialSummaryActiveCached()) {
            showAdFreeCalloutDialog();
        }

        initBraveNews();
        if (ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_DEFERRED_DEEPLINK_PLAYLIST, false)) {
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(BravePreferenceKeys.BRAVE_DEFERRED_DEEPLINK_PLAYLIST, false);
            openPlaylist(false);
        } else if (ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_DEFERRED_DEEPLINK_VPN, false)) {
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(BravePreferenceKeys.BRAVE_DEFERRED_DEEPLINK_VPN, false);
            handleDeepLinkVpn();
        } else if (BraveOriginDeepLinkHandler.consumeDeferred()) {
            mIsDeepLink = true;
            BraveOriginDeepLinkHandler.open(this);
        }

        // Added to reset app links settings for upgrade case
        if (!isFirstInstall
                && !ChromeSharedPreferences.getInstance()
                        .readBoolean(BravePrivacySettings.PREF_APP_LINKS, true)
                && ChromeSharedPreferences.getInstance()
                        .readBoolean(BravePrivacySettings.PREF_APP_LINKS_RESET, true)) {
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(BravePrivacySettings.PREF_APP_LINKS, true);
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(BravePrivacySettings.PREF_APP_LINKS_RESET, false);
        }

        if (isFirstInstall
                && ChromeSharedPreferences.getInstance()
                                .readInt(BravePreferenceKeys.BRAVE_APP_OPEN_COUNT)
                        == 1) {
            Calendar calendar = Calendar.getInstance();
            calendar.setTime(new Date());
            calendar.add(Calendar.DATE, DAYS_7);
            BraveRewardsHelper.setRewardsOnboardingIconTiming(calendar.getTimeInMillis());

            setInAppUpdateTiming();
        }

        // Check multiwindow toggle for upgrade case
        if (!isFirstInstall
                && !BraveMultiWindowUtils.isCheckUpgradeEnableMultiWindows()
                && MultiWindowUtils.getInstanceCount(PersistedInstanceType.ACTIVE) > 1
                && !BraveMultiWindowUtils.shouldEnableMultiWindows()) {
            BraveMultiWindowUtils.setCheckUpgradeEnableMultiWindows(true);
            BraveMultiWindowUtils.updateEnableMultiWindows(true);
        } else if (!BraveMultiWindowUtils.isCheckUpgradeEnableMultiWindows()) {
            BraveMultiWindowUtils.setCheckUpgradeEnableMultiWindows(true);
        }

        if (isUpstreamInAppUpdateFlowEnabled()) {
            checkAppUpdateForUpstreamFlow();
        } else if (System.currentTimeMillis()
                > ChromeSharedPreferences.getInstance()
                        .readLong(BravePreferenceKeys.BRAVE_IN_APP_UPDATE_TIMING, 0)) {
            checkAppUpdate();
        }

        if (!isFirstInstall
                && !BravePrefServiceBridge.getInstance().getPlayYTVideoInBrowserEnabled()
                && ChromeSharedPreferences.getInstance()
                        .readBoolean(BravePreferenceKeys.OPEN_YT_IN_BRAVE_DIALOG, true)
                && !BraveOriginSubscriptionPrefs.getIsCredentialSummaryActiveCached()) {
            openYtInBraveDialog();
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(BravePreferenceKeys.OPEN_YT_IN_BRAVE_DIALOG, false);
        }

        // Quick search engines views changes
        new KeyboardVisibilityHelper(BraveActivity.this, BraveActivity.this);
        AppCompatEditText urlBar = findViewById(R.id.url_bar);
        if (urlBar != null) {
            urlBar.addTextChangedListener(
                    new TextWatcher() {
                        @Override
                        public void beforeTextChanged(
                                CharSequence s, int start, int count, int after) {}

                        @Override
                        public void onTextChanged(
                                CharSequence query, int start, int before, int count) {
                            if (query.toString().isEmpty()) {
                                removeQuickActionSearchEnginesView();
                            } else {
                                if (getBraveToolbarLayout().isUrlBarFocused()
                                        && KeyboardUtils.isAndroidSoftKeyboardVisible(urlBar)) {
                                    View rootView = findViewById(android.R.id.content);
                                    Rect r = new Rect();
                                    rootView.getWindowVisibleDisplayFrame(r);
                                    int screenHeight = rootView.getRootView().getHeight();
                                    int visibleHeight = r.bottom;
                                    int heightDifference = screenHeight - visibleHeight;
                                    showQuickActionSearchEnginesView(heightDifference);
                                } else {
                                    removeQuickActionSearchEnginesView();
                                }
                            }
                        }

                        @Override
                        public void afterTextChanged(Editable s) {}
                    });
            if (ChromeSharedPreferences.getInstance()
                    .readBoolean(OnboardingPrefManager.SHOULD_SHOW_SEARCH_WIDGET_PROMO, false)) {
                mSearchWidgetPromoPanel = new SearchWidgetPromoPanel();
                showWidgetPromoPanel();
                ChromeSharedPreferences.getInstance()
                        .writeBoolean(OnboardingPrefManager.SHOULD_SHOW_SEARCH_WIDGET_PROMO, false);
            }
        }

        ContextUtils.getAppSharedPreferences().registerOnSharedPreferenceChangeListener(this);

        // Clear only on a real cold start; otherwise a fold/unfold recreation would re-run
        // this and wipe history/site data/cache mid-session. Use mIsColdStart (captured in
        // initializeState()) since getSavedInstanceState() is already reset to null here.
        if (isClearBrowsingDataOnExit() && mIsColdStart) {
            int[] dataTypesArray =
                    CollectionUtil.integerCollectionToIntArray(
                            Arrays.asList(
                                    BrowsingDataType.HISTORY,
                                    BrowsingDataType.SITE_DATA,
                                    BrowsingDataType.CACHE));
            PostTask.postTask(
                    TaskTraits.UI_DEFAULT,
                    () -> {
                        // Force-initialize ShortcutsBackend before clearing so that
                        // OnHistoryDeletions reaches an initialized backend and correctly
                        // removes omnibox shortcut suggestions.
                        BraveShortcutsUtils.initThenRun(
                                getCurrentProfile(),
                                () ->
                                        BrowsingDataBridge.getForProfile(getCurrentProfile())
                                                .clearBrowsingData(
                                                        this, dataTypesArray, TimePeriod.ALL_TIME));
                    });
        }
    }

    /**
     * Returns the active Day Zero experiment variant, or {@link
     * DayZeroHelper#DAY_ZERO_DEFAULT_VARIANT} when the stored one is unset or unknown to this
     * build.
     */
    private String getDayZeroVariant() {
        final String variant = DayZeroHelper.getDayZeroVariant();
        // Filter out day zero variants different from A and B.
        if (DayZeroHelper.DAY_ZERO_VARIANT_A.equals(variant)
                || DayZeroHelper.DAY_ZERO_VARIANT_B.equals(variant)) {
            return variant;
        }
        return DayZeroHelper.DAY_ZERO_DEFAULT_VARIANT;
    }

    private void applyChangesForYahooJp() {
        boolean isDefaultSearchEngineChanged =
                ChromeSharedPreferences.getInstance()
                        .readBoolean(BravePreferenceKeys.DEFAULT_SEARCH_ENGINE_CHANGED, false);
        TemplateUrlService templateUrlService =
                TemplateUrlServiceFactory.getForProfile(getCurrentProfile());
        Runnable onTemplateUrlServiceReady =
                () -> {
                    if (ChromeSharedPreferences.getInstance()
                            .readBoolean(BravePreferenceKeys.SEARCH_CHOICE_SCREEN_INSTALL, false)) {
                        // If the install originated from the Search Choice Screen, keep Brave as
                        // default
                        return;
                    }
                    if (isActivityFinishingOrDestroyed()) return;
                    TemplateUrl yahooJpTemplateUrl =
                            BraveSearchEngineUtils.getTemplateUrlByShortName(
                                    getCurrentProfile(), OnboardingPrefManager.YAHOO_JP);
                    if (yahooJpTemplateUrl != null
                            && !isDefaultSearchEngineChanged
                            && templateUrlService.isDefaultSearchEngineGoogle()) {
                        BraveSearchEngineUtils.setDSEPrefs(yahooJpTemplateUrl, getCurrentProfile());
                        ChromeSharedPreferences.getInstance()
                                .writeBoolean(
                                        BravePreferenceKeys.BRAVE_DEFAULT_SEARCH_ENGINE_MIGRATED_JP,
                                        true);
                    }
                };
        templateUrlService.runWhenLoaded(onTemplateUrlServiceReady);
    }

    private void setBraveAsDefaultPrivateMode() {
        Runnable onTemplateUrlServiceReady =
                () -> {
                    if (isActivityFinishingOrDestroyed()) return;
                    TemplateUrl braveTemplateUrl =
                            BraveSearchEngineUtils.getTemplateUrlByShortName(
                                    getCurrentProfile(), OnboardingPrefManager.BRAVE);
                    if (braveTemplateUrl != null) {
                        BraveSearchEngineUtils.setPrivateDSEPrefs(braveTemplateUrl);
                    }
                };
        TemplateUrlServiceFactory.getForProfile(getCurrentProfile())
                .runWhenLoaded(onTemplateUrlServiceReady);
    }

    private void enableSearchSuggestions() {
        TemplateUrl defaultSearchEngineTemplateUrl =
                BraveSearchEngineUtils.getTemplateUrlByShortName(
                        getCurrentProfile(),
                        BraveSearchEngineUtils.getDSEShortName(getCurrentProfile(), false));
        if (defaultSearchEngineTemplateUrl != null
                && BRAVE_SEARCH_ENGINE_KEYWORD.equals(
                        defaultSearchEngineTemplateUrl.getKeyword())) {
            UserPrefs.get(getCurrentProfile()).setBoolean(Pref.SEARCH_SUGGEST_ENABLED, true);
        }
    }

    private void setInAppUpdateTiming() {
        Calendar calendar = Calendar.getInstance();
        calendar.setTime(new Date());
        calendar.add(Calendar.MONTH, MONTH_1);
        ChromeSharedPreferences.getInstance()
                .writeLong(
                        BravePreferenceKeys.BRAVE_IN_APP_UPDATE_TIMING, calendar.getTimeInMillis());
    }

    private static boolean isUpstreamInAppUpdateFlowEnabled() {
        return ChromeFeatureList.isEnabled(ChromeFeatureList.IN_APP_UPDATE_FLOW);
    }

    private void completeUpdateSnackbar() {
        Snackbar snackbar =
                Snackbar.make(
                                getResources().getString(R.string.in_app_update_text),
                                new SnackbarController() {
                                    @Override
                                    public void onDismissNoAction(Object actionData) {}

                                    @Override
                                    public void onAction(Object actionData) {
                                        if (mAppUpdateManager != null) {
                                            mAppUpdateManager.completeUpdate();
                                            mAppUpdateManager.unregisterListener(
                                                    mInstallStateUpdatedListener);
                                        }
                                    }
                                },
                                Snackbar.TYPE_ACTION,
                                Snackbar.UMA_UNKNOWN)
                        .setAction(getResources().getString(R.string.update), null)
                        .setDefaultLines(false)
                        .setDuration(10000);
        Tab currentTab = getActivityTabProvider().get();
        if (currentTab != null) {
            SnackbarManager snackbarManager =
                    SnackbarManagerProvider.from(currentTab.getWindowAndroid());
            snackbarManager.showSnackbar(snackbar);
        }
    }

    private final InstallStateUpdatedListener mInstallStateUpdatedListener =
            installState -> {
                if (installState.installStatus() == InstallStatus.DOWNLOADED) {
                    completeUpdateSnackbar();
                }
            };

    private void checkAppUpdate() {
        mAppUpdateManager = AppUpdateManagerFactory.create(BraveActivity.this);
        mAppUpdateManager.registerListener(mInstallStateUpdatedListener);

        Task<AppUpdateInfo> appUpdateInfoTask = mAppUpdateManager.getAppUpdateInfo();

        appUpdateInfoTask.addOnSuccessListener(
                appUpdateInfo -> {
                    if (appUpdateInfo.updateAvailability() == UpdateAvailability.UPDATE_AVAILABLE) {
                        if (appUpdateInfo.updatePriority() >= 4 /* high priority */
                                && appUpdateInfo.isUpdateTypeAllowed(AppUpdateType.IMMEDIATE)) {
                            startAppUpdateFlow(appUpdateInfo, AppUpdateType.IMMEDIATE);
                        } else {
                            startAppUpdateFlow(appUpdateInfo, AppUpdateType.FLEXIBLE);
                        }
                    }
                });
    }

    // Flexible updates are handled by upstream's InAppUpdateController.
    private void checkAppUpdateForUpstreamFlow() {
        mAppUpdateManager = AppUpdateManagerFactory.create(BraveActivity.this);
        mAppUpdateManager
                .getAppUpdateInfo()
                .addOnSuccessListener(
                        appUpdateInfo -> {
                            int availability = appUpdateInfo.updateAvailability();
                            if (availability == UpdateAvailability.UPDATE_NOT_AVAILABLE) {
                                BraveUpdateStatusHelper.clearLatestVersion();
                                return;
                            }
                            if (availability != UpdateAvailability.UPDATE_AVAILABLE) return;

                            BraveUpdateStatusHelper.setLatestVersionCode(
                                    appUpdateInfo.availableVersionCode());
                            if (appUpdateInfo.updatePriority() >= 4 /* high priority */
                                    && appUpdateInfo.isUpdateTypeAllowed(AppUpdateType.IMMEDIATE)
                                    && System.currentTimeMillis()
                                            > ChromeSharedPreferences.getInstance()
                                                    .readLong(
                                                            BravePreferenceKeys
                                                                    .BRAVE_IN_APP_UPDATE_TIMING,
                                                            0)) {
                                startAppUpdateFlow(appUpdateInfo, AppUpdateType.IMMEDIATE);
                            }
                        });
    }

    private void startAppUpdateFlow(AppUpdateInfo appUpdateInfo, int appUpdateType) {
        if (isActivityFinishingOrDestroyed()) return;
        try {
            mAppUpdateManager.startUpdateFlowForResult(
                    appUpdateInfo, appUpdateType, BraveActivity.this, 1);
            setInAppUpdateTiming();
        } catch (IntentSender.SendIntentException e) {
            throw new RuntimeException(e);
        }
    }

    private void handleDeepLinkVpn() {
        mIsDeepLink = true;
        BraveVpnUtils.openBraveVpnPlansActivity(this);
    }

    private void checkForVpnCallout() {
        String countryCode = Locale.getDefault().getCountry();

        if (!countryCode.equals(BraveConstants.INDIA_COUNTRY_CODE)
                && BraveVpnUtils.isVpnFeatureSupported(BraveActivity.this)) {
            if (!TextUtils.isEmpty(BraveVpnPrefUtils.getPurchaseToken())
                    && !TextUtils.isEmpty(BraveVpnPrefUtils.getProductId())) {
                mIsVerification = true;
                BraveVpnNativeWorker.getInstance().verifyPurchaseToken(
                        BraveVpnPrefUtils.getPurchaseToken(), BraveVpnPrefUtils.getProductId(),
                        BraveVpnUtils.SUBSCRIPTION_PARAM_TEXT, getPackageName());
            }
        }
    }

    private void initBraveNews() {
        ThreadUtils.assertOnUiThread();
        if (BravePrefServiceBridge.getInstance().getShowNews()
                && BravePrefServiceBridge.getInstance().getNewsOptIn()) {
            BraveNewsUtils.getBraveNewsSettingsDataPerProfile(mTabModelProfileSupplier.get());
        }
    }

    public void setDormantUsersPrefs() {
        OnboardingPrefManager.getInstance().setDormantUsersPrefs();
        RetentionNotificationUtil.scheduleDormantUsersNotifications(this);
    }

    private void openPlaylist(boolean shouldHandlePlaylistActivity) {
        if (!shouldHandlePlaylistActivity) mIsDeepLink = true;

        if (ChromeSharedPreferences.getInstance()
                .readBoolean(PlaylistPreferenceUtils.SHOULD_SHOW_PLAYLIST_ONBOARDING, true)) {
            PlaylistUtils.openPlaylistMenuOnboardingActivity(BraveActivity.this);
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(PlaylistPreferenceUtils.SHOULD_SHOW_PLAYLIST_ONBOARDING, false);
        } else if (shouldHandlePlaylistActivity) {
            openPlaylistActivity(BraveActivity.this, ConstantUtils.ALL_PLAYLIST);
        }
    }

    public void openPlaylistActivity(Context context, String playlistId) {
        Intent playlistActivityIntent = new Intent(context, PlaylistHostActivity.class);
        playlistActivityIntent.putExtra(ConstantUtils.PLAYLIST_ID, playlistId);
        playlistActivityIntent.setFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP);
        playlistActivityIntent.setAction(Intent.ACTION_VIEW);
        context.startActivity(playlistActivityIntent);
    }

    private void showLinkVpnSubscriptionDialog() {
        LinkVpnSubscriptionDialogFragment linkVpnSubscriptionDialogFragment =
                new LinkVpnSubscriptionDialogFragment();
        linkVpnSubscriptionDialogFragment.setCancelable(false);
        linkVpnSubscriptionDialogFragment.show(
                getSupportFragmentManager(), "LinkVpnSubscriptionDialogFragment");
    }

    private void showAdFreeCalloutDialog() {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_AD_FREE_CALLOUT_DIALOG, false);

        BraveAdFreeCalloutDialogFragment braveAdFreeCalloutDialogFragment =
                new BraveAdFreeCalloutDialogFragment();
        braveAdFreeCalloutDialogFragment.show(
                getSupportFragmentManager(), "BraveAdFreeCalloutDialogFragment");
    }

    public void setNewTabPageManager(NewTabPageManager manager) {
        mNewTabPageManager = manager;
    }

    public void focusSearchBox() {
        if (mNewTabPageManager != null) {
            mNewTabPageManager.focusSearchBox(
                    false, AutocompleteRequestType.SEARCH, OmniboxFocusReason.FAKE_BOX_TAP, null);
        }
    }

    private void checkFingerPrintingOnUpgrade(boolean isFirstInstall) {
        if (!isFirstInstall
                && ChromeSharedPreferences.getInstance()
                                .readInt(BravePreferenceKeys.BRAVE_APP_OPEN_COUNT)
                        == 0) {
            boolean value =
                    ChromeSharedPreferences.getInstance()
                            .readBoolean(BravePrivacySettings.PREF_FINGERPRINTING_PROTECTION, true);
            if (value) {
                BraveShieldsContentSettings.setShieldsValue(
                        ProfileManager.getLastUsedRegularProfile(),
                        "",
                        BraveShieldsContentSettings.RESOURCE_IDENTIFIER_FINGERPRINTING,
                        BraveShieldsContentSettings.DEFAULT,
                        false);
            } else {
                BraveShieldsContentSettings.setShieldsValue(
                        ProfileManager.getLastUsedRegularProfile(),
                        "",
                        BraveShieldsContentSettings.RESOURCE_IDENTIFIER_FINGERPRINTING,
                        BraveShieldsContentSettings.ALLOW_RESOURCE,
                        false);
            }
        }
    }

    public void openQuickSearchEnginesSettings() {
        SettingsNavigation settingsLauncher = SettingsNavigationFactory.createSettingsNavigation();
        settingsLauncher.startSettings(this, QuickSearchEnginesFragment.class);
    }

    public void openBravePlaylistSettings() {
        SettingsNavigation settingsLauncher = SettingsNavigationFactory.createSettingsNavigation();
        settingsLauncher.startSettings(this, BravePlaylistPreferences.class);
    }

    public void openBraveNewsSettings() {
        SettingsNavigation settingsLauncher = SettingsNavigationFactory.createSettingsNavigation();
        settingsLauncher.startSettings(this, BraveNewsPreferencesV2.class);
    }

    public void openBraveContentFilteringSettings() {
        SettingsNavigation settingsLauncher = SettingsNavigationFactory.createSettingsNavigation();
        settingsLauncher.startSettings(this, ContentFilteringFragment.class);
    }

    public int getBraveThemeBackgroundColor() {
        return ContextUtils.getApplicationContext()
                .getColor(R.color.toolbar_background_color_for_ntp);
    }

    public void openBraveCreateCustomFiltersSettings() {
        SettingsNavigation settingsLauncher = SettingsNavigationFactory.createSettingsNavigation();
        settingsLauncher.startSettings(this, CreateCustomFiltersFragment.class);
    }

    public void openBraveWalletSettings() {
        SettingsNavigation settingsLauncher = SettingsNavigationFactory.createSettingsNavigation();
        settingsLauncher.startSettings(this, BraveWalletPreferences.class);
    }

    public void openBraveConnectedSitesSettings() {
        SettingsNavigation settingsLauncher = SettingsNavigationFactory.createSettingsNavigation();
        settingsLauncher.startSettings(this, BraveWalletEthereumConnectedSites.class);
    }

    public void openBraveWallet(boolean fromDapp, boolean setupAction, boolean restoreAction) {
        Intent braveWalletIntent = new Intent(this, BraveWalletActivity.class);
        braveWalletIntent.putExtra(BraveWalletActivity.IS_FROM_DAPPS, fromDapp);
        braveWalletIntent.putExtra(BraveWalletActivity.RESTART_WALLET_ACTIVITY_SETUP, setupAction);
        braveWalletIntent.putExtra(
                BraveWalletActivity.RESTART_WALLET_ACTIVITY_RESTORE, restoreAction);
        braveWalletIntent.setFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP);
        braveWalletIntent.setAction(Intent.ACTION_VIEW);
        startActivity(braveWalletIntent);
    }

    public void openBraveWalletBackup() {
        Intent braveWalletIntent = new Intent(this, BraveWalletActivity.class);
        braveWalletIntent.putExtra(BraveWalletActivity.SHOW_WALLET_ACTIVITY_BACKUP, true);
        braveWalletIntent.setFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP);
        braveWalletIntent.setAction(Intent.ACTION_VIEW);
        startActivity(braveWalletIntent);
    }

    public void viewOnBlockExplorer(
            String address, @CoinType.EnumType int coinType, NetworkInfo networkInfo) {
        Utils.openAddress("/address/" + address, this, coinType, networkInfo);
    }

    public void openBraveWalletDAppsActivity(
            final BraveWalletDAppsActivity.ActivityType activityType) {
        if (!mOpenDAppsPanels.add(getDAppsPanelKey(activityType))) {
            // The open panel reads the pending requests itself, so it covers this one too.
            return;
        }
        final Intent braveWalletIntent = BraveWalletDAppsActivity.getIntent(this, activityType);
        startActivityForResult(braveWalletIntent, BraveConstants.DAPPS_PANEL_REQUEST_CODE);
    }

    private void onDAppsPanelClosed(final int resultCode, @Nullable final Intent result) {
        final BraveWalletDAppsActivity.ActivityType panel =
                BraveWalletDAppsActivity.getActivityType(result);
        if (panel != null) {
            mOpenDAppsPanels.remove(getDAppsPanelKey(panel));
        } else {
            // Without its kind the closed panel cannot be identified, so tracking starts over and
            // no kind stays blocked.
            mOpenDAppsPanels.clear();
        }
        if (resultCode == RESULT_OK) {
            // Requests may have queued up while the panel was open: after it last read its queue,
            // or of a kind the selection chain stopped short of.
            showPendingDAppsRequests();
        }
    }

    /** Opens a panel for the first pending DApps request, as a provider asking for one does. */
    private void showPendingDAppsRequests() {
        if (mKeyringService == null || !BraveWalletPreferences.getPrefWeb3NotificationsEnabled()) {
            return;
        }
        mKeyringService.isLocked(
                locked -> {
                    if (!locked) {
                        maybeShowSignSolTransactionsRequestLayout(() -> {});
                    }
                });
    }

    /** Returns the key DApps panels of {@code activityType} are recorded under. */
    private static BraveWalletDAppsActivity.ActivityType getDAppsPanelKey(
            final BraveWalletDAppsActivity.ActivityType activityType) {
        // The two sign panels hand requests over to each other, so one covers both.
        return activityType == BraveWalletDAppsActivity.ActivityType.SIWE_MESSAGE
                ? BraveWalletDAppsActivity.ActivityType.SIGN_MESSAGE
                : activityType;
    }

    public MiscAndroidMetrics getMiscAndroidMetrics() {
        return mMiscAndroidMetrics;
    }

    private void checkForYandexSE() {
        if (ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.SEARCH_CHOICE_SCREEN_INSTALL, false)) {
            // If the install originated from the Search Choice Screen, keep Brave as default
            return;
        }
        String countryCode = Locale.getDefault().getCountry();
        if (sYandexRegions.contains(countryCode)) {
            Profile lastUsedRegularProfile = ProfileManager.getLastUsedRegularProfile();
            TemplateUrl yandexTemplateUrl =
                    BraveSearchEngineUtils.getTemplateUrlByShortName(
                            lastUsedRegularProfile, OnboardingPrefManager.YANDEX);
            if (yandexTemplateUrl != null) {
                BraveSearchEngineUtils.setDSEPrefs(yandexTemplateUrl, lastUsedRegularProfile);
            }
        }
    }

    private void checkForNotificationData() {
        Intent notifIntent = getIntent();
        if (notifIntent != null
                && notifIntent.getStringExtra(RetentionNotificationUtil.NOTIFICATION_TYPE)
                        != null) {
            String notificationType =
                    notifIntent.getStringExtra(RetentionNotificationUtil.NOTIFICATION_TYPE);
            switch (notificationType) {
                case RetentionNotificationUtil.HOUR_3:
                case RetentionNotificationUtil.HOUR_24:
                case RetentionNotificationUtil.EVERY_SUNDAY:
                    checkForBraveStats();
                    break;
                case RetentionNotificationUtil.DAY_6:
                    if (getActivityTab() != null
                            && getActivityTab().getUrl().getSpec() != null
                            && !UrlUtilities.isNtpUrl(getActivityTab().getUrl().getSpec())) {
                        getTabCreator(false).launchUrl(
                                UrlConstants.NTP_URL, TabLaunchType.FROM_CHROME_UI);
                    }
                    break;
                case RetentionNotificationUtil.DAY_10:
                case RetentionNotificationUtil.DAY_30:
                case RetentionNotificationUtil.DAY_35:
                    openRewardsPanel();
                    break;
                case RetentionNotificationUtil.DORMANT_USERS_DAY_14:
                case RetentionNotificationUtil.DORMANT_USERS_DAY_25:
                case RetentionNotificationUtil.DORMANT_USERS_DAY_40:
                    showDormantUsersEngagementDialog(notificationType);
                    break;
            }
        }
    }

    public void checkForBraveStats() {
        if (OnboardingPrefManager.getInstance().isBraveStatsEnabled()) {
            BraveStatsUtil.showBraveStats();
        } else {
            if (getActivityTab() != null
                    && getActivityTab().getUrl().getSpec() != null
                    && !UrlUtilities.isNtpUrl(getActivityTab().getUrl().getSpec())) {
                OnboardingPrefManager.getInstance().setFromNotification(true);
                if (getTabCreator(false) != null) {
                    getTabCreator(false).launchUrl(
                            UrlConstants.NTP_URL, TabLaunchType.FROM_CHROME_UI);
                }
            } else {
                showOnboardingV2(false);
            }
        }
    }

    public void showOnboardingV2(boolean fromStats) {
        try {
            OnboardingPrefManager.getInstance().setNewOnboardingShown(true);
            FragmentManager fm = getSupportFragmentManager();
            HighlightDialogFragment fragment = (HighlightDialogFragment) fm.findFragmentByTag(
                    HighlightDialogFragment.TAG_FRAGMENT);
            FragmentTransaction transaction = fm.beginTransaction();

            if (fragment != null) {
                transaction.remove(fragment);
            }

            fragment = new HighlightDialogFragment();
            Bundle fragmentBundle = new Bundle();
            fragmentBundle.putBoolean(OnboardingPrefManager.FROM_STATS, fromStats);
            fragment.setArguments(fragmentBundle);
            transaction.add(fragment, HighlightDialogFragment.TAG_FRAGMENT);
            transaction.commitAllowingStateLoss();
        } catch (IllegalStateException e) {
            Log.e("HighlightDialogFragment", e.getMessage());
        }
    }

    public void hideRewardsOnboardingIcon() {
        BraveToolbarLayoutImpl layout = getBraveToolbarLayout();
        layout.hideRewardsOnboardingIcon();
    }

    private void createNotificationChannel() {
        // Create the NotificationChannel, but only on API 26+ because
        // the NotificationChannel class is new and not in the support library
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            int importance = NotificationManager.IMPORTANCE_DEFAULT;
            NotificationChannel channel = new NotificationChannel(
                    CHANNEL_ID, getString(R.string.brave_browser), importance);
            channel.setDescription(
                    getString(R.string.brave_browser_notification_channel_description));
            // Register the channel with the system; you can't change the importance
            // or other notification behaviors after this
            NotificationManager notificationManager = getSystemService(NotificationManager.class);
            notificationManager.createNotificationChannel(channel);
        }
    }

    private boolean isNoRestoreState() {
        return ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_CLOSE_TABS_ON_EXIT, false);
    }

    private boolean isClearBrowsingDataOnExit() {
        return ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_CLEAR_ON_EXIT, false);
    }

    public void dismissShieldsTooltip() {
        BraveToolbarLayoutImpl layout = getBraveToolbarLayout();
        layout.dismissShieldsTooltip();
    }

    public void openRewardsPanel() {
        BraveToolbarLayoutImpl layout = getBraveToolbarLayout();
        layout.openRewardsPanel();
    }

    public Profile getCurrentProfile() {
        Tab tab = getActivityTab();
        if (tab == null) {
            return ProfileManager.getLastUsedRegularProfile();
        }

        return Profile.fromWebContents(tab.getWebContents());
    }

    /** Close all tabs (including active tab) whose URL origin matches with a given origin. */
    public void closeAllTabsByOrigin(@NonNull final String origin) {
        final TabModel tabModel = getCurrentTabModel();

        Set<Integer> tabIndexes = getTabIndexesByUrlOrigin(tabModel, origin);
        for (Integer index : tabIndexes) {
            Tab tab = tabModel.getTabAt(index);
            if (tab != null) {
                tab.setClosing(true);
                tabModel.getTabRemover().closeTabs(TabClosureParams.closeTab(tab).build(), false);
            }
        }
    }

    /**
     * Selects an existing tab if it matches a given origin, marks it as active and returns it.
     *
     * @return Active tab if it exists, {@code null} otherwise.
     */
    public Tab selectExistingUrlOriginTab(@NonNull final String origin) {
        TabModel tabModel = getCurrentTabModel();
        Set<Integer> tabIndexes = getTabIndexesByUrlOrigin(tabModel, origin);

        // Find if tab exists, including tab already active.
        if (!tabIndexes.isEmpty()) {
            int index = tabIndexes.iterator().next();
            Tab tab = tabModel.getTabAt(tabIndexes.iterator().next());
            // Set active tab
            tabModel.setIndex(index, TabSelectionType.FROM_USER);
            return tab;
        } else {
            return null;
        }
    }

    /**
     * Find the {@link Tab} indexes whose URL starts with the specified base URL.
     *
     * @param model The {@link TabModel} to act on.
     * @param origin The URL origin to search for.
     * @return A set of indexes pointing to the matching {@link Tab}s or empty set if no matches are
     *     found.
     */
    @NonNull
    private static Set<Integer> getTabIndexesByUrlOrigin(
            @NonNull final TabList model, @NonNull final String origin) {
        final Set<Integer> result = new HashSet<>();
        int count = model.getCount();

        for (int i = 0; i < count; i++) {
            if (model.getTabAt(i).getUrl().getOrigin().getSpec().contentEquals(origin)) {
                result.add(i);
            }
        }
        return result;
    }

    public Tab selectExistingTab(String url) {
        Tab tab = getActivityTab();
        if (tab != null && tab.getUrl().getSpec().equals(url)) {
            return tab;
        }

        TabModel tabModel = getCurrentTabModel();
        int tabIndex = TabModelUtils.getTabIndexByUrl(tabModel, url);

        // Find if tab exists
        if (tabIndex != TabModel.INVALID_TAB_INDEX) {
            tab = tabModel.getTabAt(tabIndex);
            // Set active tab
            tabModel.setIndex(tabIndex, TabSelectionType.FROM_USER);
            return tab;
        } else {
            return null;
        }
    }

    public Tab openNewOrSelectExistingTab(String url, boolean refresh) {
        Tab tab = selectExistingTab(url);
        if (tab != null) {
            if (refresh) {
                tab.reload();
            }
            return tab;
        } else { // Open a new tab
            return getTabCreator(false).launchUrl(url, TabLaunchType.FROM_CHROME_UI);
        }
    }

    public void openNewOrRefreshExistingTab(
            @NonNull final String origin, @NonNull final String url) {
        Tab tab = selectExistingUrlOriginTab(origin);
        if (tab != null) {
            tab.reload();
        } else {
            // Open a new tab.
            getTabCreator(false).launchUrl(url, TabLaunchType.FROM_CHROME_UI);
        }
    }

    public Tab openNewOrSelectExistingTab(String url) {
        return openNewOrSelectExistingTab(url, false);
    }

    private void clearWalletModelServices() {
        if (mWalletModel == null) {
            return;
        }

        mWalletModel.resetServices(
                getApplicationContext(), null, null, null, null, null, null, null, null);
    }

    public void setupWalletModel() {
        // Don't setup wallet model if disabled by policy
        if (BraveWalletPolicy.isDisabledByPolicy(mTabModelProfileSupplier.get())) {
            return;
        }
        PostTask.postTask(
                TaskTraits.UI_DEFAULT,
                () -> {
                    if (mWalletModel == null) {
                        mWalletModel =
                                new WalletModel(
                                        getApplicationContext(),
                                        mKeyringService,
                                        mBlockchainRegistry,
                                        mJsonRpcService,
                                        mTxService,
                                        mEthTxManagerProxy,
                                        mSolanaTxManagerProxy,
                                        mAssetRatioService,
                                        mBraveWalletService);
                    } else {
                        mWalletModel.resetServices(
                                getApplicationContext(),
                                mKeyringService,
                                mBlockchainRegistry,
                                mJsonRpcService,
                                mTxService,
                                mEthTxManagerProxy,
                                mSolanaTxManagerProxy,
                                mAssetRatioService,
                                mBraveWalletService);
                    }
                    setupObservers();
                });
    }

    @MainThread
    private void setupObservers() {
        ThreadUtils.assertOnUiThread();
        if (mWalletModel == null) {
            return;
        }
        clearObservers();
        mWalletModel
                .getCryptoModel()
                .getPendingTxHelper()
                .mSelectedPendingRequest
                .observe(
                        this,
                        transactionInfo -> {
                            if (transactionInfo == null) {
                                return;
                            }
                            // don't show dapps panel if the wallet is locked and requests are being
                            // processed by the approve dialog already
                            mKeyringService.isLocked(
                                    locked -> {
                                        if (locked) {
                                            return;
                                        }

                                        if (!mIsProcessingPendingDappsTxRequest) {
                                            mIsProcessingPendingDappsTxRequest = true;
                                            openBraveWalletDAppsActivity(
                                                    BraveWalletDAppsActivity.ActivityType
                                                            .CONFIRM_TRANSACTION);
                                        }

                                        // update badge if there's a pending tx
                                        updateWalletBadgeVisibility();
                                    });
                        });

        mWalletModel
                .getDappsModel()
                .mWalletIconNotificationVisible
                .observe(this, this::setWalletBadgeVisibility);

        mWalletModel
                .getDappsModel()
                .mPendingWalletAccountCreationRequest
                .observe(
                        this,
                        request -> {
                            if (request == null) return;
                            mWalletModel
                                    .getKeyringModel()
                                    .isWalletLocked(
                                            isLocked -> {
                                                if (!BraveWalletPreferences
                                                        .getPrefWeb3NotificationsEnabled()) {
                                                    return;
                                                }
                                                if (isLocked) {
                                                    Tab tab = getActivityTab();
                                                    if (tab != null) {
                                                        walletInteractionDetected(
                                                                tab.getWebContents());
                                                    }
                                                    showWalletPanel(false);
                                                    return;
                                                }
                                                for (CryptoAccountTypeInfo info :
                                                        mWalletModel
                                                                .getCryptoModel()
                                                                .getSupportedCryptoAccountTypes()) {
                                                    if (info.getCoinType()
                                                            == request.getCoinType()) {
                                                        Intent intent =
                                                                AddAccountActivity
                                                                        .createIntentToAddAccount(
                                                                                this,
                                                                                info.getCoinType());
                                                        startActivity(intent);
                                                        mWalletModel
                                                                .getDappsModel()
                                                                .removeProcessedAccountCreationRequest( // presubmit: ignore-long-line
                                                                        request);
                                                        break;
                                                    }
                                                }
                                            });
                        });

        mWalletModel
                .getCryptoModel()
                .getPanelNetworkModel()
                .mNeedToCreateAccountForNetwork
                .observe(
                        this,
                        networkInfo -> {
                            if (networkInfo == null) return;

                            MaterialAlertDialogBuilder builder =
                                    new MaterialAlertDialogBuilder(
                                                    this, R.style.BraveWalletAlertDialogTheme)
                                            .setMessage(
                                                    getString(
                                                            R.string
                                                                    .brave_wallet_create_account_description, // presubmit: ignore-long-line
                                                            networkInfo.symbolName))
                                            .setPositiveButton(
                                                    R.string.brave_action_yes,
                                                    (dialog, which) -> {
                                                        mWalletModel
                                                                .createAccountAndSetDefaultNetwork(
                                                                        networkInfo);
                                                    })
                                            .setNegativeButton(
                                                    R.string.brave_action_no,
                                                    (dialog, which) -> {
                                                        mWalletModel
                                                                .getCryptoModel()
                                                                .getPanelNetworkModel()
                                                                .clearCreateAccountState();
                                                        dialog.dismiss();
                                                    });
                            builder.show();
                        });
    }

    @MainThread
    private void clearObservers() {
        ThreadUtils.assertOnUiThread();
        if (mWalletModel == null) {
            return;
        }
        mWalletModel
                .getCryptoModel()
                .getPendingTxHelper()
                .mSelectedPendingRequest
                .removeObservers(this);
        mWalletModel.getDappsModel().mWalletIconNotificationVisible.removeObservers(this);
        mWalletModel
                .getCryptoModel()
                .getPanelNetworkModel()
                .mNeedToCreateAccountForNetwork
                .removeObservers(this);
    }

    private void showBraveRateDialog() {
        BraveRateDialogFragment rateDialogFragment = BraveRateDialogFragment.newInstance(false);
        rateDialogFragment.show(getSupportFragmentManager(), BraveRateDialogFragment.TAG_FRAGMENT);
    }

    private void openYtInBraveDialog() {
        OpenYtInBraveDialogFragment mOpenYtInBraveDialogFragment =
                new OpenYtInBraveDialogFragment();
        mOpenYtInBraveDialogFragment.show(
                getSupportFragmentManager(), "OpenYtInBraveDialogFragment");
    }

    public void showDormantUsersEngagementDialog(String notificationType) {
        if (BraveOriginSubscriptionPrefs.getIsCredentialSummaryActiveCached()) {
            return;
        }
        if (!BraveSetDefaultBrowserUtils.isBraveSetAsDefaultBrowser(BraveActivity.this)) {
            DormantUsersEngagementDialogFragment dormantUsersEngagementDialogFragment =
                    new DormantUsersEngagementDialogFragment();
            dormantUsersEngagementDialogFragment.setNotificationType(notificationType);
            dormantUsersEngagementDialogFragment.show(
                    getSupportFragmentManager(), "DormantUsersEngagementDialogFragment");
            setDormantUsersPrefs();
        }
    }

    private static Activity getActivityOfType(Class<?> classOfActivity) {
        for (Activity ref : ApplicationStatus.getRunningActivities()) {
            if (!classOfActivity.isInstance(ref)) continue;

            return ref;
        }

        return null;
    }

    public void openBraveLeo() {
        BraveLeoUtils.verifySubscription(null);
        Tab currentTab = getActivityTabProvider().get();
        if (currentTab != null) {
            BraveLeoUtils.openLeoUrlForTab(currentTab.getWebContents());
        }
    }

    public void showRewardsPage() {
        getBraveToolbarLayout().showRewardsPage();
    }

    /**
     * @see BraveYouTubePictureInPictureController#onSessionRequested
     */
    @Override
    public void onYouTubePictureInPictureRequested(final WebContents webContents) {
        getYouTubePictureInPictureController().onSessionRequested(webContents);
    }

    /**
     * @see BraveYouTubePictureInPictureController#onSessionEnterFailed
     */
    @Override
    public void onYouTubePictureInPictureEnterFailed() {
        getYouTubePictureInPictureController().onSessionEnterFailed();
    }

    /**
     * @see BraveYouTubePictureInPictureController#isActive
     */
    @Override
    public boolean isYouTubePictureInPictureActive() {
        return getYouTubePictureInPictureController().isActive();
    }

    /**
     * @see BraveYouTubePictureInPictureController#onFullscreenInterrupted
     */
    @Override
    public void onYouTubePictureInPictureFullscreenInterrupted() {
        getYouTubePictureInPictureController().onFullscreenInterrupted();
    }

    /**
     * @see BraveYouTubePictureInPictureController#onNewTabDuringPictureInPicture
     */
    @Override
    public void onYouTubePictureInPictureNewTab() {
        getYouTubePictureInPictureController().onNewTabDuringPictureInPicture();
    }

    /**
     * Applies a night-mode theme recreation from the controller while a YouTube PiP session was
     * active. Exists as a shim because {@code super.onNightModeStateChanged()} is not reachable
     * from the controller.
     *
     * @see BraveYouTubePictureInPictureController#maybeDeferNightModeRecreate
     */
    public void applyDeferredNightModeRecreate() {
        super.onNightModeStateChanged();
    }

    /**
     * Ensures the browsing layout is showing when a Brave-managed YouTube PiP session hands the UI
     * back to the activity. The activity can be recreated into the tab switcher while the PiP
     * window is up (e.g. a configuration change mid-session), and expanding the PiP must land the
     * user on the video tab, not the switcher. Performs the same overview-to-browsing transition as
     * upstream's {@code exitOverviewModeOnActorPiPExpand}, but implemented locally: that helper
     * belongs to the actor (Glic) feature, which Brave keeps disabled, so depending on it would
     * couple this flow to an API upstream may refactor away with the actor code.
     */
    public void exitOverviewModeForYouTubePictureInPicture() {
        final LayoutManagerImpl layoutManager = getLayoutManagerSupplier().get();
        if (isInOverviewMode() && layoutManager != null) {
            layoutManager.showLayout(LayoutType.BROWSING, /* animate= */ false);
        }
    }

    private BraveYouTubePictureInPictureController getYouTubePictureInPictureController() {
        if (mYouTubePictureInPictureController == null) {
            mYouTubePictureInPictureController = new BraveYouTubePictureInPictureController(this);
        }
        return mYouTubePictureInPictureController;
    }

    public static ChromeTabbedActivity getChromeTabbedActivity() {
        return (ChromeTabbedActivity) getActivityOfType(ChromeTabbedActivity.class);
    }

    public static CustomTabActivity getCustomTabActivity() {
        return (CustomTabActivity) getActivityOfType(CustomTabActivity.class);
    }

    @NonNull
    public static BraveActivity getBraveActivity() throws BraveActivityNotFoundException {
        BraveActivity activity = (BraveActivity) getActivityOfType(BraveActivity.class);
        if (activity != null) {
            return activity;
        }

        throw new BraveActivityNotFoundException("BraveActivity Not Found");
    }

    @NonNull
    public static BraveActivity getBraveActivityFromTaskId(int taskId)
            throws BraveActivityNotFoundException {

        for (Activity ref : ApplicationStatus.getRunningActivities()) {
            if (!BraveActivity.class.isInstance(ref) || ref.getTaskId() != taskId) continue;

            return (BraveActivity) ref;
        }

        throw new BraveActivityNotFoundException("BraveActivity Not Found");
    }

    @Override
    public void onNewIntent(Intent intent) {
        boolean isOriginPromoDeepLink = BraveOriginDeepLinkHandler.consumeFromIntent(intent);
        super.onNewIntent(intent);
        if (isOriginPromoDeepLink) {
            mIsDeepLink = true;
            BraveOriginDeepLinkHandler.open(this);
        }
        if (intent != null) {
            String openUrl = intent.getStringExtra(BraveActivity.OPEN_URL);
            if (!TextUtils.isEmpty(openUrl) && !BraveIntentHandler.isUrlUnsafe(openUrl)) {
                try {
                    openNewOrSelectExistingTab(openUrl);
                } catch (NullPointerException e) {
                    Log.e("BraveActivity", "opening new tab " + e.getMessage());
                }
            }
        }
        checkForNotificationData();
    }

    @Override
    public void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode == BraveConstants.DAPPS_PANEL_REQUEST_CODE) {
            onDAppsPanelClosed(resultCode, data);
        } else if (resultCode == RESULT_OK
                && (requestCode == BraveConstants.VERIFY_WALLET_ACTIVITY_REQUEST_CODE
                        || requestCode == BraveConstants.USER_WALLET_ACTIVITY_REQUEST_CODE
                        || requestCode == BraveConstants.SITE_BANNER_REQUEST_CODE)) {
            if (data != null) {
                String open_url = data.getStringExtra(BraveActivity.OPEN_URL);
                if (!TextUtils.isEmpty(open_url) && !BraveIntentHandler.isUrlUnsafe(open_url)) {
                    openNewOrSelectExistingTab(open_url);
                }
            }
        } else if (resultCode == RESULT_OK
                && requestCode == BraveConstants.DEFAULT_BROWSER_ROLE_REQUEST_CODE) {
            // We don't need to anything with the result here.
        }
        super.onActivityResult(requestCode, resultCode, data);
    }

    @Override
    public void onRequestPermissionsResult(
            int requestCode, @NonNull String[] permissions, @NonNull int[] grantResults) {
        FragmentManager fm = getSupportFragmentManager();
        BraveStatsBottomSheetDialogFragment fragment =
                (BraveStatsBottomSheetDialogFragment) fm.findFragmentByTag(
                        BraveStatsUtil.STATS_FRAGMENT_TAG);
        if (fragment != null) {
            fragment.onRequestPermissionsResult(requestCode, permissions, grantResults);
        }

        if (requestCode == BraveStatsUtil.SHARE_STATS_WRITE_EXTERNAL_STORAGE_PERM
                && grantResults.length != 0
                && grantResults[0] == PackageManager.PERMISSION_GRANTED) {
            BraveStatsUtil.shareStats(R.layout.brave_stats_share_layout);
        }
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
    }

    @Override
    public void performPreInflationStartup() {
        BraveDbUtil dbUtil = BraveDbUtil.getInstance();
        if (dbUtil.dbOperationRequested()) {
            AlertDialog dialog =
                    new AlertDialog.Builder(this, R.style.ThemeOverlay_BrowserUI_AlertDialog)
                            .setMessage(
                                    dbUtil.performDbExportOnStart()
                                            ? getString(
                                                    R.string.brave_db_processing_export_alert_info)
                                            : getString(
                                                    R.string.brave_db_processing_import_alert_info))
                            .setCancelable(false)
                            .create();
            dialog.setCanceledOnTouchOutside(false);
            if (dbUtil.performDbExportOnStart()) {
                dbUtil.setPerformDbExportOnStart(false);
                dbUtil.exportRewardsDb(dialog);
            } else if (dbUtil.performDbImportOnStart() && !dbUtil.dbImportFile().isEmpty()) {
                dbUtil.setPerformDbImportOnStart(false);
                dbUtil.importRewardsDb(dialog, dbUtil.dbImportFile());
            }
            dbUtil.cleanUpDbOperationRequest();
        }
        super.performPreInflationStartup();
        mRootUiCoordinator
                .getIncognitoReauthControllerSupplier()
                .onAvailable(irc -> mIncognitoReauthController = irc);
    }

    @Override
    protected @LaunchIntentDispatcher.Action int maybeDispatchLaunchIntent(
            Intent intent, Bundle savedInstanceState) {
        boolean notificationUpdate = IntentUtils.safeGetBooleanExtra(
                intent, BravePreferenceKeys.BRAVE_UPDATE_EXTRA_PARAM, false);
        if (notificationUpdate) {
            setUpdatePreferences();
        }

        return super.maybeDispatchLaunchIntent(intent, savedInstanceState);
    }

    private void setUpdatePreferences() {
        Calendar currentTime = Calendar.getInstance();
        long milliSeconds = currentTime.getTimeInMillis();

        SharedPreferences sharedPref = getApplicationContext().getSharedPreferences(
                BravePreferenceKeys.BRAVE_NOTIFICATION_PREF_NAME, 0);
        SharedPreferences.Editor editor = sharedPref.edit();

        editor.putLong(BravePreferenceKeys.BRAVE_MILLISECONDS_NAME, milliSeconds);
        editor.apply();
    }

    public MonotonicObservableSupplier<BrowserControlsManager> getBrowserControlsManagerSupplier() {
        return mBrowserControlsManagerSupplier;
    }

    @NativeMethods
    interface Natives {
        void restartStatsUpdater();
        String getSafeBrowsingApiKey();
    }

    private void initBraveWalletService() {
        if (mBraveWalletService != null) {
            return;
        }

        mBraveWalletService = BraveWalletServiceFactory.getInstance().getBraveWalletService(this);
    }

    private void initKeyringService() {
        if (mKeyringService != null) {
            return;
        }

        mKeyringService = BraveWalletServiceFactory.getInstance().getKeyringService(this);
    }

    private void initJsonRpcService() {
        if (mJsonRpcService != null) {
            return;
        }

        mJsonRpcService = BraveWalletServiceFactory.getInstance().getJsonRpcService(this);
    }

    private void initTxService() {
        if (mTxService != null) {
            return;
        }

        mTxService = BraveWalletServiceFactory.getInstance().getTxService(this);
    }

    private void initEthTxManagerProxy() {
        if (mEthTxManagerProxy != null) {
            return;
        }

        mEthTxManagerProxy = BraveWalletServiceFactory.getInstance().getEthTxManagerProxy(this);
    }

    private void initSolanaTxManagerProxy() {
        if (mSolanaTxManagerProxy != null) {
            return;
        }

        mSolanaTxManagerProxy =
                BraveWalletServiceFactory.getInstance().getSolanaTxManagerProxy(this);
    }

    private void initBlockchainRegistry() {
        if (mBlockchainRegistry != null) {
            return;
        }

        mBlockchainRegistry = BlockchainRegistryFactory.getInstance().getBlockchainRegistry(this);
    }

    private void initAssetRatioService() {
        if (mAssetRatioService != null) {
            return;
        }

        mAssetRatioService = BraveWalletServiceFactory.getInstance().getAssetRatioService(this);
    }

    @Override
    public void initMiscAndroidMetricsFromAWorkerThread() {
        runOnUiThread(
                () -> {
                    initMiscAndroidMetrics();
                });
    }

    private void initMiscAndroidMetrics() {
        ThreadUtils.assertOnUiThread();
        if (mMiscAndroidMetrics != null) {
            return;
        }
        if (mMiscAndroidMetricsConnectionErrorHandler == null) {
            mMiscAndroidMetricsConnectionErrorHandler =
                    new MiscAndroidMetricsConnectionErrorHandler(this);
        }

        MiscAndroidMetricsFactory.getInstance()
                .getMetricsService(mMiscAndroidMetricsConnectionErrorHandler)
                .then(
                        miscAndroidMetrics -> {
                            mMiscAndroidMetrics = miscAndroidMetrics;
                            mMiscAndroidMetrics.recordPrivacyHubEnabledStatus(
                                    OnboardingPrefManager.getInstance().isBraveStatsEnabled());
                            mMiscAndroidMetrics.recordSetAsDefault(
                                    BraveSetDefaultBrowserUtils.isAppSetAsDefaultBrowser(
                                            BraveActivity.this));
                            Intent launchIntent = getIntent();
                            if (launchIntent != null
                                    && Intent.ACTION_VIEW.equals(launchIntent.getAction())
                                    && launchIntent.getData() != null) {
                                mMiscAndroidMetrics.recordIntentUrl(
                                        launchIntent.getData().toString());
                            }
                            if (mUsageMonitor == null) {
                                mUsageMonitor = UsageMonitor.getInstance(mMiscAndroidMetrics);
                            }
                            mUsageMonitor.start();
                        });
    }

    private void initWalletNativeServices() {
        // Don't initialize wallet services if disabled by policy
        if (BraveWalletPolicy.isDisabledByPolicy(mTabModelProfileSupplier.get())) {
            return;
        }
        initBlockchainRegistry();
        initTxService();
        initEthTxManagerProxy();
        initSolanaTxManagerProxy();
        initAssetRatioService();
        initBraveWalletService();
        initKeyringService();
        initJsonRpcService();
        setupWalletModel();
    }

    private void cleanUpWalletNativeServices() {
        clearWalletModelServices();
        if (mKeyringService != null) mKeyringService.close();
        if (mAssetRatioService != null) mAssetRatioService.close();
        if (mBlockchainRegistry != null) mBlockchainRegistry.close();
        if (mJsonRpcService != null) mJsonRpcService.close();
        if (mTxService != null) mTxService.close();
        if (mEthTxManagerProxy != null) mEthTxManagerProxy.close();
        if (mSolanaTxManagerProxy != null) mSolanaTxManagerProxy.close();
        if (mBraveWalletService != null) mBraveWalletService.close();
        mKeyringService = null;
        mBlockchainRegistry = null;
        mJsonRpcService = null;
        mTxService = null;
        mEthTxManagerProxy = null;
        mSolanaTxManagerProxy = null;
        mAssetRatioService = null;
        mBraveWalletService = null;
    }

    @Override
    public void cleanUpMiscAndroidMetrics() {
        if (mUsageMonitor != null) {
            mUsageMonitor.stop();
        }
        if (mMiscAndroidMetrics != null) mMiscAndroidMetrics.close();
        mMiscAndroidMetrics = null;
    }

    @NonNull
    private BraveToolbarLayoutImpl getBraveToolbarLayout() {
        BraveToolbarLayoutImpl layout = findViewById(R.id.toolbar);
        assert layout != null;
        return layout;
    }

    public void addOrEditBookmark(final Tab tabToBookmark) {
        RateUtils.getInstance().setPrefAddedBookmarkCount();
        ((TabBookmarker) mTabBookmarkerSupplier.get()).addOrEditBookmark(tabToBookmark);
    }

    public void showBookmarkManager(Profile profile, Tab currentTab) {
        if (mBookmarkManagerOpenerSupplier.get() != null) {
            mBookmarkManagerOpenerSupplier.get().showBookmarkManager(this, currentTab, profile);
        }
    }

    // We call that method with an interval
    // BraveSafeBrowsingApiHandler.SAFE_BROWSING_INIT_INTERVAL_MS,
    // as upstream does, to keep the GmsCore process alive.
    private void executeInitSafeBrowsing(long delay) {
        // SafeBrowsingBridge.getSafeBrowsingState() has to be executed on a main thread
        PostTask.postDelayedTask(
                TaskTraits.UI_DEFAULT,
                () -> {
                    SafeBrowsingBridge safeBrowsingBridge =
                            new SafeBrowsingBridge(getCurrentProfile());
                    if (safeBrowsingBridge.getSafeBrowsingState()
                            != SafeBrowsingState.NO_SAFE_BROWSING) {
                        // initSafeBrowsing could be executed on a background thread
                        PostTask.postTask(
                                TaskTraits.USER_VISIBLE_MAY_BLOCK,
                                () -> {
                                    BraveSafeBrowsingApiHandler.getInstance().initSafeBrowsing();
                                });
                    }
                    executeInitSafeBrowsing(
                            BraveSafeBrowsingApiHandler.SAFE_BROWSING_INIT_INTERVAL_MS);
                },
                delay);
    }

    public void updateBottomSheetPosition(int orientation) {
        if (BottomToolbarConfiguration.isBraveBottomControlsEnabled()) {
            // Ensure the bottom sheet's container is adjusted to the height of the bottom toolbar.
            ViewGroup sheetContainer = findViewById(R.id.sheet_container);
            assert sheetContainer != null;

            if (sheetContainer != null) {
                CoordinatorLayout.LayoutParams params =
                        (CoordinatorLayout.LayoutParams) sheetContainer.getLayoutParams();
                params.bottomMargin =
                        orientation == Configuration.ORIENTATION_LANDSCAPE
                                ? 0
                                : getResources()
                                        .getDimensionPixelSize(R.dimen.brave_bottom_toolbar_height);
                sheetContainer.setLayoutParams(params);
            }
        }
    }

    @Override
    protected void onOrientationChange(int orientation) {
        super.onOrientationChange(orientation);
        // The activity is not destroyed during orientation changes, but
        // if the search widget promo panel is shown, it's important to recalculate its position
        // as it's different between landscape and portrait.
        if (mSearchWidgetPromoPanel != null && mSearchWidgetPromoPanel.isShowing()) {
            showWidgetPromoPanel();
        }
    }

    /**
     * Overrides the default orientation request to respect the system rotation lock.
     *
     * <p>On Android, web content (e.g. YouTube's fullscreen player) can call the
     * screen.orientation.lock() JavaScript API which eventually reaches this method and forces the
     * device into landscape mode — even when the user has locked rotation in system quick settings.
     * This does not happen on iOS because Safari ignores web orientation lock requests when the
     * system lock is active.
     *
     * <p>This override mirrors the iOS behavior: if the user has locked rotation via the system
     * setting (accelerometer_rotation == 0), any web-initiated landscape orientation request is
     * silently ignored. The app's own legitimate portrait locks (e.g. onboarding screens, wallet)
     * are unaffected because they use portrait or unspecified constants, not landscape ones.
     */
    @Override
    public void setRequestedOrientation(int requestedOrientation) {
        if (isSystemRotationLocked() && isLandscapeOrientation(requestedOrientation)) {
            // Silently ignore the landscape request — respect the user's rotation lock.
            return;
        }
        super.setRequestedOrientation(requestedOrientation);
    }

    /** Returns true if the user has locked screen rotation in system quick settings. */
    private boolean isSystemRotationLocked() {
        return Settings.System.getInt(
                        getContentResolver(), Settings.System.ACCELEROMETER_ROTATION, 1)
                == 0;
    }

    /**
     * Returns true if the given orientation constant would force the screen into landscape.
     * Covers all landscape variants defined in {@link ActivityInfo}.
     */
    private boolean isLandscapeOrientation(int orientation) {
        return orientation == ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
                || orientation == ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
                || orientation == ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE
                || orientation == ActivityInfo.SCREEN_ORIENTATION_USER_LANDSCAPE;
    }

    private void hideWidgetPromoPanel() {
        if (mSearchWidgetPromoPanel != null) {
            mSearchWidgetPromoPanel.dismiss();
            mSearchWidgetPromoPanel = null;
        }
    }

    private void showWidgetPromoPanel() {
        if (mSearchWidgetPromoPanel != null) {
            final View rootView = requireViewById(android.R.id.content);
            rootView.post(
                    () -> {
                        // Check again that mSearchWidgetPromoPanel is not null otherwise
                        // it may cause NPE on some edge cases.
                        if (isActivityFinishingOrDestroyed() || mSearchWidgetPromoPanel == null) {
                            return;
                        }
                        mSearchWidgetPromoPanel.showIfNeeded(
                                rootView, getBottomOffsetForWidgetPromo(), BraveActivity.this);
                    });
        }
    }

    private int getBottomOffsetForWidgetPromo() {
        // The bottom address bar is part of the bottom controls height, like the bottom toolbar.
        if (BottomToolbarConfiguration.isToolbarTopAnchored()
                && !BottomToolbarConfiguration.isBraveBottomControlsEnabled()) {
            return 0;
        }

        final BrowserControlsManager browserControlsManager = mBrowserControlsManagerSupplier.get();
        if (browserControlsManager == null) {
            return 0;
        }

        return browserControlsManager.getBottomControlsHeight();
    }

    /**
     * Calls to {@link ChromeTabbedActivity#maybeHandleUrlIntent} will be redirected here via
     * bytecode changes.
     */
    public boolean maybeHandleUrlIntent(Intent intent) {
        String appLinkAction = intent.getAction();
        Uri appLinkData = intent.getData();

        if (Intent.ACTION_VIEW.equals(appLinkAction) && appLinkData != null) {
            String lastPathSegment = appLinkData.getLastPathSegment();
            if (lastPathSegment != null
                    && (lastPathSegment.equalsIgnoreCase(BraveConstants.DEEPLINK_ANDROID_PLAYLIST)
                            || lastPathSegment.equalsIgnoreCase(
                                    BraveConstants.DEEPLINK_ANDROID_VPN))) {
                return false;
            }
        }
        // Call ChromeTabbedActivity's version.
        return (boolean)
                BraveReflectionUtil.invokeMethod(
                        ChromeTabbedActivity.class,
                        this,
                        "maybeHandleUrlIntent",
                        Intent.class,
                        intent);
    }

    public RootUiCoordinator getRootUiCoordinator() {
        return mRootUiCoordinator;
    }

    public MultiInstanceManager getMultiInstanceManager() {
        return (MultiInstanceManager)
                BraveReflectionUtil.getField(
                        ChromeTabbedActivity.class, "mMultiInstanceManager", this);
    }

    /**
     * Removes the browser's tasks from the Recents screen. Terminating only finishes the activities
     * and kills the process, which leaves the task behind, so Brave still looks like it is running
     * after the user chose to exit.
     */
    private void removeTasksFromRecents() {
        // Activity#finishAndRemoveTask() is preferred for this instance because it sets
        // isFinishing() synchronously, see MultiInstanceManagerApi31#closeInstance. AppTask covers
        // the remaining windows, including those whose activity is no longer loaded.
        finishAndRemoveTask();
        final ActivityManager activityManager =
                (ActivityManager) getSystemService(Context.ACTIVITY_SERVICE);
        if (activityManager == null) {
            return;
        }
        for (ActivityManager.AppTask task : activityManager.getAppTasks()) {
            task.finishAndRemoveTask();
        }
    }

    private void exitBrave() {
        LayoutInflater inflater =
                (LayoutInflater) getSystemService(Context.LAYOUT_INFLATER_SERVICE);
        View view = inflater.inflate(R.layout.brave_exit_confirmation, null);
        DialogInterface.OnClickListener onClickListener =
                (dialog, button) -> {
                    if (button == AlertDialog.BUTTON_POSITIVE) {
                        removeTasksFromRecents();
                        ApplicationLifetime.terminate(false);
                    } else {
                        dialog.dismiss();
                    }
                };

        AlertDialog.Builder alert =
                new AlertDialog.Builder(this, R.style.ThemeOverlay_BrowserUI_AlertDialog);
        AlertDialog alertDialog =
                alert.setTitle(R.string.menu_exit)
                        .setView(view)
                        .setPositiveButton(R.string.brave_action_yes, onClickListener)
                        .setNegativeButton(R.string.brave_action_no, onClickListener)
                        .create();
        alertDialog.getDelegate().setHandleNativeActionModesEnabled(false);
        alertDialog.show();
    }

    @Override
    public void shredSiteData() {
        Tab currentTab = getActivityTab();
        if (currentTab != null) {
            shredData(currentTab);
        }
    }

    @Override
    public boolean isShredButtonVisible() {
        return mIncognitoReauthController == null
                || !mIncognitoReauthController.isIncognitoReauthPending();
    }

    @Override
    public void setShredButtonVisibilityObserver(
            IncognitoReauthManager.IncognitoReauthCallback callback) {
        if (mIncognitoReauthController == null) {
            return;
        }
        mIncognitoReauthController.addIncognitoReauthCallback(callback);
    }

    @Override
    public void removeShredButtonVisibilityObserver(
            IncognitoReauthManager.IncognitoReauthCallback callback) {
        if (mIncognitoReauthController == null) {
            return;
        }
        mIncognitoReauthController.removeIncognitoReauthCallback(callback);
    }

    private void shredData(Tab currentTab) {
        LayoutInflater inflater =
                (LayoutInflater) getSystemService(Context.LAYOUT_INFLATER_SERVICE);
        View view = inflater.inflate(R.layout.brave_shred_data_confirmation, null);
        DialogInterface.OnClickListener onClickListener =
                (dialog, button) -> {
                    if (button == AlertDialog.BUTTON_POSITIVE) {
                        FirstPartyStorageCleanerAnimationFragment.show(BraveActivity.this);
                        BraveFirstPartyStorageCleanerUtils.cleanupTLDFirstPartyStorage(currentTab);
                    } else {
                        dialog.dismiss();
                    }
                };
        GURL lastCommittedUrl = currentTab.getWebContents().getLastCommittedUrl();
        TextView confirmationTextView =
                view.findViewById(R.id.brave_shred_data_confirmation_dialog);
        confirmationTextView.setText(
                getString(
                        R.string.brave_shred_data_confirmation,
                        lastCommittedUrl.getOrigin().getSpec()));

        AlertDialog.Builder alert =
                new AlertDialog.Builder(this, R.style.ThemeOverlay_BrowserUI_AlertDialog);
        AlertDialog alertDialog =
                alert.setTitle(R.string.brave_shred_data_dialog_title)
                        .setView(view)
                        .setPositiveButton(
                                R.string.brave_shred_data_dialog_ok_button_text, onClickListener)
                        .setNegativeButton(R.string.brave_cancel, onClickListener)
                        .create();
        alertDialog.getDelegate().setHandleNativeActionModesEnabled(false);
        alertDialog.show();
    }

    public void showQuickActionSearchEnginesView(int keypadHeight) {
        if (mQuickSearchEnginesView != null
                || !QuickSearchEnginesUtil.getQuickSearchEnginesFeature()) {
            return;
        }
        mQuickSearchEnginesView =
                getLayoutInflater().inflate(R.layout.quick_search_engines_view, null);
        RecyclerView recyclerView =
                (RecyclerView)
                        mQuickSearchEnginesView.findViewById(
                                R.id.quick_search_engines_recyclerview);
        LinearLayoutManager linearLayoutManager =
                new LinearLayoutManager(BraveActivity.this, LinearLayoutManager.HORIZONTAL, false);
        recyclerView.setLayoutManager(linearLayoutManager);

        ImageView quickSearchEnginesSettings =
                (ImageView)
                        mQuickSearchEnginesView.findViewById(R.id.quick_search_engines_settings);
        quickSearchEnginesSettings.setOnClickListener(
                new View.OnClickListener() {
                    @Override
                    public void onClick(View v) {
                        openQuickSearchEnginesSettings();
                    }
                });

        Runnable onQuickSearchEnginesReady =
                () -> {
                    if (isActivityFinishingOrDestroyed()) return;

                    quickSearchEnginesReady(recyclerView, keypadHeight);
                };
        TemplateUrlServiceFactory.getForProfile(getCurrentProfile())
                .runWhenLoaded(onQuickSearchEnginesReady);
    }

    private void quickSearchEnginesReady(RecyclerView recyclerView, int keypadHeight) {
        Profile profile = getCurrentProfile();
        List<QuickSearchEnginesModel> searchEngines =
                QuickSearchEnginesUtil.getQuickSearchEnginesForView(profile);

        QuickSearchEnginesModel defaultQuickSearchEnginesModel =
                QuickSearchEnginesUtil.getDefaultSearchEngine(profile);
        searchEngines.add(0, defaultQuickSearchEnginesModel);

        if (!profile.isOffTheRecord()
                && BraveLeoPrefUtils.isLeoEnabled()
                && BraveLeoPrefUtils.shouldShowLeoQuickSearchEngine()
                && !BraveLeoPrefUtils.isLeoDisabledByPolicy(profile)) {
            QuickSearchEnginesModel leoQuickSearchEnginesModel =
                    new QuickSearchEnginesModel(
                            "",
                            "",
                            "",
                            true,
                            QuickSearchEnginesModel.QuickSearchEnginesModelType.AI_ASSISTANT);
            searchEngines.add(0, leoQuickSearchEnginesModel);
        }

        QuickSearchEnginesViewAdapter adapter =
                new QuickSearchEnginesViewAdapter(searchEngines, this);
        recyclerView.setAdapter(adapter);
        if (mQuickSearchEnginesView.getParent() == null) {
            ViewGroup rootView = findViewById(android.R.id.content);
            FrameLayout.LayoutParams params =
                    new FrameLayout.LayoutParams(
                            FrameLayout.LayoutParams.MATCH_PARENT,
                            FrameLayout.LayoutParams.WRAP_CONTENT);
            params.gravity = Gravity.BOTTOM;
            params.bottomMargin = keypadHeight; // Position the view above the keyboard
            rootView.addView(mQuickSearchEnginesView, params);
        }
    }

    public void removeQuickActionSearchEnginesView() {
        if (mQuickSearchEnginesView != null && mQuickSearchEnginesView.getParent() != null) {
            ((ViewGroup) mQuickSearchEnginesView.getParent()).removeView(mQuickSearchEnginesView);
            mQuickSearchEnginesView = null;
        }
    }

    private void maybeExecuteLeoVoicePrompt() {
        Intent intent = getIntent();
        WebContents webContents = getCurrentWebContents();
        if (intent != null
                && IntentUtils.safeGetBooleanExtra(
                        intent, IntentHandler.EXTRA_INVOKED_FROM_APP_WIDGET, false)
                && IntentUtils.safeGetBooleanExtra(
                        intent, BraveIntentHandler.EXTRA_INVOKED_FROM_APP_WIDGET_LEO, false)
                && !IntentUtils.safeGetBooleanExtra(
                        intent, BraveIntentHandler.EXTRA_LEO_VOICE_PROMPT_INVOKED, false)
                && webContents != null) {
            // Marks that Leo prompt was invoked to avoid re-invoke on resume
            intent.putExtra(BraveIntentHandler.EXTRA_LEO_VOICE_PROMPT_INVOKED, true);
            new BraveLeoVoiceRecognitionHandler(
                            webContents.getTopLevelNativeWindow(), webContents, "")
                    .startVoiceRecognition();
        }
    }

    // QuickSearchCallback
    @Override
    public void onSearchEngineClick(int position, QuickSearchEnginesModel quickSearchEnginesModel) {
        if (mMiscAndroidMetrics != null) {
            mMiscAndroidMetrics.recordQuickSearch(
                    quickSearchEnginesModel.getType()
                            == QuickSearchEnginesModel.QuickSearchEnginesModelType.AI_ASSISTANT,
                    quickSearchEnginesModel.getKeyword());
        }
        if (getActivityTab() == null) {
            return;
        }
        String query = getBraveToolbarLayout().getLocationBarQuery();
        if (position == 0
                && quickSearchEnginesModel.getType()
                        == QuickSearchEnginesModel.QuickSearchEnginesModelType.AI_ASSISTANT) {
            BraveLeoUtils.openLeoQuery(getActivityTab().getWebContents(), "", query, true);
        } else {
            String quickSearchEngineUrl =
                    GOOGLE_SEARCH_ENGINE_KEYWORD.equals(quickSearchEnginesModel.getKeyword())
                            ? QuickSearchEnginesUtil.GOOGLE_SEARCH_ENGINE_URL
                            : quickSearchEnginesModel.getUrl();
            String searchUrl =
                    quickSearchEngineUrl
                            .replace("{searchTerms}", query)
                            .replace("{inputEncoding}", "UTF-8");

            final String quickSearchVariation;
            if (mDayZeroVariant != null
                    && mDayZeroVariant.equals(DayZeroHelper.DAY_ZERO_VARIANT_A)) {
                // Control variant.
                quickSearchVariation = "-c";
            } else if (mDayZeroVariant != null
                    && mDayZeroVariant.equals(DayZeroHelper.DAY_ZERO_VARIANT_B)) {
                // Test variant.
                quickSearchVariation = "-t";
            } else {
                // Default.
                quickSearchVariation = "";
            }
            // Tells the Brave search backend the query started from the quick search bar.
            // Leaves any other engine's URL untouched.
            searchUrl =
                    BraveIntentHandler.maybeReplaceBraveSearchSource(
                            searchUrl,
                            BraveIntentHandler.ANDROID_QUICK_SEARCH + quickSearchVariation);
            getActivityTab().loadUrl(new LoadUrlParams(searchUrl));
        }
        getBraveToolbarLayout().clearOmniboxFocus();
    }

    @Override
    public void loadSearchEngineLogo(
            ImageView logoView, QuickSearchEnginesModel quickSearchEnginesModel) {
        QuickSearchEnginesUtil.loadSearchEngineLogo(
                getCurrentProfile(), logoView, quickSearchEnginesModel.getKeyword());
    }

    @Override
    public void onKeyboardOpened(int keyboardHeight) {
        runOnUiThread(
                () -> {
                    hideWidgetPromoPanel();
                    if (!isFinishing()
                            && !isDestroyed()
                            && getBraveToolbarLayout().isUrlBarFocused()
                            && !getBraveToolbarLayout().getLocationBarQuery().isEmpty()) {
                        showQuickActionSearchEnginesView(keyboardHeight);
                    }
                });
    }

    @Override
    public void onKeyboardClosed() {
        hideWidgetPromoPanel();
        removeQuickActionSearchEnginesView();
    }

    @Override
    public void onSharedPreferenceChanged(
            SharedPreferences sharedPreferences, @Nullable String key) {
        if (ChromePreferenceKeys.TOOLBAR_TOP_ANCHORED.equals(key)) {
            // Upstream moves the address bar live. Only Brave's bottom controls, which the bottom
            // bar replaces, are built once per run.
            if (BottomToolbarConfiguration.isAndroidBottomBarEnabled()) return;
            Activity currentActivity = ApplicationStatus.getLastTrackedFocusedActivity();
            if (currentActivity == null) {
                currentActivity = this;
            }
            BraveRelaunchUtils.askForRelaunch(currentActivity);
        }
    }

    @Override
    public void onNewIntentWithNative(Intent intent) {
        // If intent comes from our own package, check if we need to redirect upstream's urls (for
        // help, support, etc.).
        if (intent != null
                && intent.getAction() != null
                && Intent.ACTION_VIEW.equals(intent.getAction())
                && intent.getPackage() != null
                && intent.getPackage().equals(getPackageName())) {
            String url = IntentHandler.getUrlFromIntent(intent);
            if (url != null) {
                if (url.equals(BraveIntentHandler.CONNECTION_INFO_HELP_URL)) {
                    intent.setData(Uri.parse(BraveIntentHandler.BRAVE_CONNECTION_INFO_HELP_URL));
                } else if (url.equals(BraveIntentHandler.FALLBACK_SUPPORT_URL)) {
                    intent.setData(Uri.parse(BraveIntentHandler.BRAVE_FALLBACK_SUPPORT_URL));
                }
            }
        }
    }

    @Override
    public void onTabStateInitializedHandler() {
        // NO_RESTORE_STATE is a process-global sticky switch. Remove it here so a later
        // fold/unfold recreation does not re-run ChromeTabbedActivity.clearState() and wipe
        // the session. Safe: both readers (CTA#initializeState, which consumes it before the
        // async onTabStateInitialized, and IncognitoRestoreAppLaunchDrawBlocker) run earlier.
        CommandLine.getInstance().removeSwitch(ChromeSwitches.NO_RESTORE_STATE);

        Profile profile = getCurrentProfile();
        if (profile != null && mIsColdStart && !mAppCloseShredTriggered) {
            // Schedule the first-party storage cleanup only on a real cold start; on a
            // fold/unfold recreation it would shred and close every APP_EXIT ("App close")
            // tab mid-session. One-shot guard so it runs at most once per cold start.
            mAppCloseShredTriggered = true;
            BraveFirstPartyStorageCleanerUtils.triggerCurrentAppStateNotification(profile);
        }
    }

    // Upstream binds the bridge to the current model's profile. When recreated in incognito that
    // is the incognito browser window, which closing the incognito tabs destroys under the bridge.
    // The regular window lives as long as the activity.
    @Override
    protected void addWindowingFeatures(
            ChromeAndroidTask chromeAndroidTask,
            Profile profile,
            ActivityWindowAndroid activityWindowAndroid) {
        chromeAndroidTask.addFeature(
                new ChromeAndroidTaskFeatureKey(
                        ExtensionWindowControllerBridge.class,
                        getTabModelSelector().getModel(/* incognito= */ false).getProfile(),
                        activityWindowAndroid),
                ExtensionWindowControllerBridgeFactory::create);
    }
}
