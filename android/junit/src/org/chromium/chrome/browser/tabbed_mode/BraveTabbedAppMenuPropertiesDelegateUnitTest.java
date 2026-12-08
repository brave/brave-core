/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.tabbed_mode;

import static androidx.test.espresso.matcher.ViewMatchers.assertThat;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.verifyNoInteractions;
import static org.mockito.Mockito.when;

import android.content.Context;
import android.graphics.Bitmap;
import android.os.Bundle;
import android.view.ContextThemeWrapper;
import android.view.View;

import org.hamcrest.Matchers;
import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.Captor;
import org.mockito.Mock;
import org.mockito.Mockito;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowPackageManager;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.Callback;
import org.chromium.base.ContextUtils;
import org.chromium.base.TriState;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.OneshotSupplierImpl;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.base.supplier.SettableNullableObservableSupplier;
import org.chromium.base.test.BaseRobolectricTestRule;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.util.Features.DisableFeatures;
import org.chromium.base.test.util.Features.EnableFeatures;
import org.chromium.brave.browser.extensions.BraveAndroidExtensions;
import org.chromium.brave.browser.extensions.BraveAndroidExtensionsJni;
import org.chromium.brave.browser.extensions.BraveExtensionsMenuCoordinator;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ActivityTabProvider;
import org.chromium.chrome.browser.app.appmenu.AppMenuPropertiesDelegateImpl.MenuGroup;
import org.chromium.chrome.browser.app.appmenu.BraveExtensionsMenuItemViewBinder;
import org.chromium.chrome.browser.bookmarks.BookmarkModel;
import org.chromium.chrome.browser.bookmarks.PowerBookmarkUtils;
import org.chromium.chrome.browser.commerce.ShoppingServiceFactory;
import org.chromium.chrome.browser.enterprise.util.ManagedBrowserUtils;
import org.chromium.chrome.browser.enterprise.util.ManagedBrowserUtilsJni;
import org.chromium.chrome.browser.feed.FeedFeatures;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.glic.GlicEnabling;
import org.chromium.chrome.browser.glic.GlicEnablingJni;
import org.chromium.chrome.browser.hub.HubManager;
import org.chromium.chrome.browser.hub.Pane;
import org.chromium.chrome.browser.hub.PaneId;
import org.chromium.chrome.browser.hub.PaneManager;
import org.chromium.chrome.browser.incognito.IncognitoUtils;
import org.chromium.chrome.browser.incognito.IncognitoUtilsJni;
import org.chromium.chrome.browser.incognito.reauth.IncognitoReauthController;
import org.chromium.chrome.browser.layouts.LayoutStateProvider;
import org.chromium.chrome.browser.layouts.LayoutType;
import org.chromium.chrome.browser.multiwindow.MultiWindowModeStateDispatcher;
import org.chromium.chrome.browser.multiwindow.MultiWindowTestUtils;
import org.chromium.chrome.browser.offlinepages.OfflinePageUtils;
import org.chromium.chrome.browser.preferences.BravePref;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.profiles.ProfileManager;
import org.chromium.chrome.browser.readaloud.ReadAloudController;
import org.chromium.chrome.browser.recent_tabs.RecentlyClosedEntriesManager;
import org.chromium.chrome.browser.signin.services.IdentityServicesProvider;
import org.chromium.chrome.browser.signin.services.SigninManager;
import org.chromium.chrome.browser.sync.SyncServiceFactory;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tabmodel.TabModel;
import org.chromium.chrome.browser.tabmodel.TabModelSelector;
import org.chromium.chrome.browser.toolbar.ToolbarManager;
import org.chromium.chrome.browser.translate.TranslateBridge;
import org.chromium.chrome.browser.translate.TranslateBridgeJni;
import org.chromium.chrome.browser.ui.appmenu.AppMenuDelegate;
import org.chromium.chrome.browser.ui.appmenu.AppMenuHandler;
import org.chromium.chrome.browser.ui.appmenu.AppMenuItemProperties;
import org.chromium.chrome.browser.ui.default_browser_promo.DefaultBrowserPromoUtils;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager;
import org.chromium.chrome.browser.ui.native_page.NativePage;
import org.chromium.chrome.browser.ui.side_ui.SideUiStateProvider;
import org.chromium.components.browser_ui.accessibility.PageZoomManager;
import org.chromium.components.browser_ui.accessibility.PageZoomUtils;
import org.chromium.components.browser_ui.site_settings.WebsitePreferenceBridge;
import org.chromium.components.browser_ui.site_settings.WebsitePreferenceBridgeJni;
import org.chromium.components.commerce.core.CommerceFeatureUtils;
import org.chromium.components.commerce.core.CommerceFeatureUtilsJni;
import org.chromium.components.commerce.core.ShoppingService;
import org.chromium.components.content_settings.ContentSetting;
import org.chromium.components.prefs.PrefService;
import org.chromium.components.signin.identitymanager.IdentityManager;
import org.chromium.components.sync.SyncService;
import org.chromium.components.user_prefs.UserPrefs;
import org.chromium.components.user_prefs.UserPrefsJni;
import org.chromium.components.webapps.AppBannerManager;
import org.chromium.components.webapps.AppBannerManagerJni;
import org.chromium.content_public.browser.NavigationController;
import org.chromium.content_public.browser.WebContents;
import org.chromium.google_apis.gaia.GoogleServiceAuthError;
import org.chromium.google_apis.gaia.GoogleServiceAuthErrorState;
import org.chromium.ui.accessibility.AccessibilityStateTestHelper;
import org.chromium.ui.modaldialog.ModalDialogManager;
import org.chromium.ui.modelutil.MVCListAdapter;
import org.chromium.ui.modelutil.PropertyModel;
import org.chromium.url.GURL;
import org.chromium.url.JUnitTestGURLs;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** Unit tests for {@link BraveTabbedAppMenuPropertiesDelegate}. */
@RunWith(BaseRobolectricTestRunner.class)
@DisableFeatures({
    BraveFeatureList.BRAVE_PLAYLIST,
    ChromeFeatureList.FEED_AUDIO_OVERVIEWS,
    ChromeFeatureList.GLIC,
    ChromeFeatureList.LENS_OVERLAY_ANDROID,
    ChromeFeatureList.SUBMENUS_IN_APP_MENU,
    ChromeFeatureList.SUBMENUS_IN_APP_MENU_LFF,
    ChromeFeatureList.TTC,
    BraveFeatureList.BRAVE_ANDROID_EXTENSIONS,
    BraveFeatureList.BRAVE_SHRED,
    BraveFeatureList.BRAVE_ANDROID_MERGE_INSTALL_PWA_AND_CREATE_SHORTCUT,
})
@EnableFeatures({
    BraveFeatureList.AI_CHAT,
    ChromeFeatureList.IN_APP_WINDOW_MANAGER_DEPRECATION,
})
public class BraveTabbedAppMenuPropertiesDelegateUnitTest {
    private static final String EXTENSIONS_ITEM_VISIBILITY_KEY =
            String.format(
                    Locale.ENGLISH,
                    BravePreferenceKeys.CUSTOMIZABLE_BRAVE_MENU_ITEM_ID_FORMAT,
                    "brave_extensions_menu_id");

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private Tab mTab;
    @Mock private WebContents mWebContents;
    @Mock private NativePage mNativePage;
    @Mock private NavigationController mNavigationController;
    @Mock private MultiWindowModeStateDispatcher mMultiWindowModeStateDispatcher;
    @Mock private TabModelSelector mTabModelSelector;
    @Mock private TabModel mTabModel;
    @Mock private TabModel mIncognitoTabModel;
    @Mock private ToolbarManager mToolbarManager;
    @Mock private LayoutStateProvider mLayoutStateProvider;
    @Mock private ManagedBrowserUtils.Natives mManagedBrowserUtilsJniMock;
    @Mock private BraveAndroidExtensions.Natives mBraveAndroidExtensionsJniMock;
    @Mock private Profile mProfile;
    @Mock private AppMenuDelegate mAppMenuDelegate;
    @Mock private ModalDialogManager mDialogManager;
    @Mock private SnackbarManager mSnackbarManager;
    @Mock private OfflinePageUtils.Internal mOfflinePageUtils;
    @Mock private SigninManager mSigninManager;
    @Mock private IdentityManager mIdentityManager;
    @Mock private IdentityServicesProvider mIdentityService;
    @Mock private IncognitoUtils.Natives mIncognitoUtilsJniMock;
    @Mock public WebsitePreferenceBridge.Natives mWebsitePreferenceBridgeJniMock;
    @Mock private IncognitoReauthController mIncognitoReauthControllerMock;
    @Mock private CommerceFeatureUtils.Natives mCommerceFeatureUtilsJniMock;
    @Mock private ShoppingService mShoppingService;
    @Mock private AppBannerManager.Natives mAppBannerManagerJniMock;
    @Mock private ReadAloudController mReadAloudController;
    @Mock private UserPrefs.Natives mUserPrefsNatives;
    @Mock private PrefService mPrefService;
    @Mock private SyncService mSyncService;
    @Mock private TranslateBridge.Natives mTranslateBridgeJniMock;
    @Mock private PageZoomManager mPageZoomManagerMock;
    @Mock private DefaultBrowserPromoUtils mDefaultBrowserPromoUtilsMock;
    @Mock private HubManager mHubManager;
    @Mock private PaneManager mPaneManager;
    @Mock private Pane mPane;
    @Mock private RecentlyClosedEntriesManager mRecentlyClosedEntriesManager;
    @Mock private SideUiStateProvider mSideUiStateProvider;
    @Mock private GlicEnabling.Natives mGlicEnablingJniMock;
    @Mock private BraveExtensionsMenuCoordinator mExtensionsMenuCoordinator;
    @Captor private ArgumentCaptor<Callback<String>> mActionUpdatedListenerCaptor;

    // Null unless a test pins extensions.
    private @Nullable BraveExtensionsMenuCoordinator mProvidedExtensionsMenuCoordinator;

    private ShadowPackageManager mShadowPackageManager;

    private final OneshotSupplierImpl<LayoutStateProvider> mLayoutStateProviderSupplier =
            new OneshotSupplierImpl<>();
    private final OneshotSupplierImpl<IncognitoReauthController>
            mIncognitoReauthControllerSupplier = new OneshotSupplierImpl<>();
    private final OneshotSupplierImpl<HubManager> mHubManagerSupplier = new OneshotSupplierImpl<>();
    private final SettableNullableObservableSupplier<BookmarkModel> mBookmarkModelSupplier =
            ObservableSuppliers.createNullable();
    private final SettableMonotonicObservableSupplier<ReadAloudController>
            mReadAloudControllerSupplier = ObservableSuppliers.createMonotonic();
    private final ActivityTabProvider mActivityTabProvider = new ActivityTabProvider();
    private SaveAndShareItemBuilder mSaveAndShareItemBuilder;

    private BraveTabbedAppMenuPropertiesDelegate mTabbedAppMenuPropertiesDelegate;

    // Boolean flags to test multi-window menu visibility for various combinations.
    private boolean mIsMultiInstance;
    private boolean mIsMultiWindow;
    private boolean mIsTabletScreen;
    private boolean mIsMultiWindowApiSupported;
    private boolean mIsMoveToOtherWindowSupported;

    // Used to ensure all the combinations are tested.
    private final boolean[] mFlagCombinations = new boolean[1 << 5];

    private final boolean mCanActivateTabLayoutToggleMenu = true;

    @Before
    public void setUp() {
        Context context = new ExtensionsProviderContext();

        mShadowPackageManager = Shadows.shadowOf(context.getPackageManager());

        mLayoutStateProviderSupplier.set(mLayoutStateProvider);
        mIncognitoReauthControllerSupplier.set(mIncognitoReauthControllerMock);
        mReadAloudControllerSupplier.set(mReadAloudController);
        when(mTab.getWebContents()).thenReturn(mWebContents);
        when(mTab.getProfile()).thenReturn(mProfile);
        when(mWebContents.getNavigationController()).thenReturn(mNavigationController);
        when(mNavigationController.getUseDesktopUserAgent()).thenReturn(false);
        when(mTabModelSelector.isTabStateInitialized()).thenReturn(true);
        when(mTabModelSelector.getCurrentModel()).thenReturn(mTabModel);
        when(mTabModelSelector.getModel(false)).thenReturn(mTabModel);
        when(mTabModelSelector.getModel(true)).thenReturn(mIncognitoTabModel);
        when(mTabModel.isIncognito()).thenReturn(false);
        when(mIncognitoTabModel.isIncognito()).thenReturn(true);
        when(mTabModel.getProfile()).thenReturn(mProfile);
        ManagedBrowserUtilsJni.setInstanceForTesting(mManagedBrowserUtilsJniMock);
        BraveAndroidExtensionsJni.setInstanceForTesting(mBraveAndroidExtensionsJniMock);
        ProfileManager.setLastUsedProfileForTesting(mProfile);
        WebsitePreferenceBridgeJni.setInstanceForTesting(mWebsitePreferenceBridgeJniMock);
        OfflinePageUtils.setInstanceForTesting(mOfflinePageUtils);
        when(mIdentityService.getSigninManager(any(Profile.class))).thenReturn(mSigninManager);
        when(mSigninManager.getIdentityManager()).thenReturn(mIdentityManager);
        IdentityServicesProvider.setInstanceForTests(mIdentityService);
        when(mIdentityService.getIdentityManager(any(Profile.class))).thenReturn(mIdentityManager);
        when(mIdentityManager.hasPrimaryAccount()).thenReturn(true);

        GlicEnabling.setEnabledForTesting(false);
        PageZoomUtils.setShouldShowMenuItemForTesting(TriState.FALSE);
        FeedFeatures.setFakePrefsForTest(mPrefService);
        AppBannerManagerJni.setInstanceForTesting(mAppBannerManagerJniMock);
        Mockito.when(mAppBannerManagerJniMock.getInstallableWebAppManifestId(any()))
                .thenReturn(null);
        UserPrefsJni.setInstanceForTesting(mUserPrefsNatives);
        when(mUserPrefsNatives.get(mProfile)).thenReturn(mPrefService);

        when(mSyncService.getAuthError())
                .thenReturn(new GoogleServiceAuthError(GoogleServiceAuthErrorState.NONE));
        when(mSyncService.isEngineInitialized()).thenReturn(true);
        when(mSyncService.isPassphraseRequiredForPreferredDataTypes()).thenReturn(false);
        when(mSyncService.isTrustedVaultKeyRequiredForPreferredDataTypes()).thenReturn(false);
        when(mSyncService.isTrustedVaultRecoverabilityDegraded()).thenReturn(false);

        SyncServiceFactory.setInstanceForTesting(mSyncService);

        IncognitoUtilsJni.setInstanceForTesting(mIncognitoUtilsJniMock);

        GlicEnablingJni.setInstanceForTesting(mGlicEnablingJniMock);

        TranslateBridgeJni.setInstanceForTesting(mTranslateBridgeJniMock);
        Mockito.when(mTranslateBridgeJniMock.canManuallyTranslate(any(), anyBoolean()))
                .thenReturn(false);

        mHubManagerSupplier.set(mHubManager);
        when(mHubManager.getPaneManager()).thenReturn(mPaneManager);
        when(mPaneManager.getFocusedPaneSupplier())
                .thenReturn(ObservableSuppliers.createMonotonic(mPane));
        when(mPane.getPaneId()).thenReturn(PaneId.TAB_SWITCHER);

        PowerBookmarkUtils.setPriceTrackingEligibleForTesting(false);
        BraveTabbedAppMenuPropertiesDelegate delegate =
                new BraveTabbedAppMenuPropertiesDelegate(
                        context,
                        mActivityTabProvider,
                        mMultiWindowModeStateDispatcher,
                        mTabModelSelector,
                        mToolbarManager,
                        new View(context),
                        mAppMenuDelegate,
                        mLayoutStateProviderSupplier,
                        mBookmarkModelSupplier,
                        mDialogManager,
                        mSnackbarManager,
                        mIncognitoReauthControllerSupplier,
                        mReadAloudControllerSupplier,
                        mPageZoomManagerMock,
                        mHubManagerSupplier,
                        /* openInAppMenuItemProvider= */ null,
                        /* recentlyClosedEntriesManagerSupplier= */ () ->
                                mRecentlyClosedEntriesManager,
                        () -> mSideUiStateProvider,
                        /* xrSpaceModeObservableSupplier= */ ObservableSuppliers.createNonNull(
                                false),
                        /* canActivateTabLayoutToggleMenu= */ () ->
                                mCanActivateTabLayoutToggleMenu);
        delegate.setIsJunitTesting(true);
        BaseRobolectricTestRule.runAllBackgroundAndUi();
        mTabbedAppMenuPropertiesDelegate = Mockito.spy(delegate);
        mSaveAndShareItemBuilder =
                Mockito.spy(
                        mTabbedAppMenuPropertiesDelegate.getSaveAndShareItemBuilderForTesting());
        mTabbedAppMenuPropertiesDelegate.setSaveAndShareItemBuilderForTesting(
                mSaveAndShareItemBuilder);

        MultiWindowTestUtils.resetInstanceInfo();

        CommerceFeatureUtilsJni.setInstanceForTesting(mCommerceFeatureUtilsJniMock);
        ShoppingServiceFactory.setShoppingServiceForTesting(mShoppingService);
        DefaultBrowserPromoUtils.setInstanceForTesting(mDefaultBrowserPromoUtilsMock);
    }

    @After
    public void tearDown() {
        AccessibilityStateTestHelper.setIsKnownScreenReaderEnabledForTesting(false);
        // Reset the "Enable tab groups" master switch to its default so it does not leak into
        // other tests in the run.
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_TAB_GROUPS_FEATURE_ENABLED, true);
        ChromeSharedPreferences.getInstance().removeKey(EXTENSIONS_ITEM_VISIBILITY_KEY);
    }

    private void assertMenuItemsAreEqual(
            MVCListAdapter.ModelList modelList, Integer... expectedItems) {
        List<Integer> actualItems = new ArrayList<>();
        for (MVCListAdapter.ListItem item : modelList) {
            actualItems.add(item.model.get(AppMenuItemProperties.MENU_ITEM_ID));
        }

        assertThat(
                "Populated menu items were:" + getMenuTitles(modelList),
                actualItems,
                Matchers.containsInAnyOrder(expectedItems));
    }

    private void setUpIncognitoMocks() {
        doReturn(true).when(mTabbedAppMenuPropertiesDelegate).isIncognitoEnabled();
        doReturn(false).when(mIncognitoReauthControllerMock).isIncognitoReauthPending();
        doReturn(false).when(mIncognitoReauthControllerMock).isReauthPageShowing();
    }

    @Test
    @Config(qualifiers = "sw320dp")
    public void testBravePageMenuItems_Ntp() {
        setUpMocksForPageMenu();
        when(mTab.getUrl()).thenReturn(JUnitTestGURLs.NTP_URL);
        when(mTab.isNativePage()).thenReturn(true);
        when(mNativePage.isPdf()).thenReturn(false);
        when(mTab.getNativePage()).thenReturn(mNativePage);
        doReturn(false)
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldShowTranslateMenuItem(any(Tab.class));

        assertEquals(MenuGroup.PAGE_MENU, mTabbedAppMenuPropertiesDelegate.getMenuGroup());
        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        Integer[] expectedItems = {
            R.id.new_tab_menu_id,
            R.id.new_incognito_tab_menu_id,
            R.id.add_to_group_menu_id,
            R.id.divider_line_id,
            R.id.open_history_menu_id,
            // info_menu_id and page_info_divider_line_id are not shown on NTP
            // (shouldShowPageInfoItem returns false for NTP pages).
            R.id.downloads_menu_id,
            R.id.all_bookmarks_menu_id,
            R.id.brave_wallet_id,
            R.id.brave_leo_id,
            R.id.recent_tabs_menu_id,
            R.id.divider_line_id,
            R.id.preferences_id,
            R.id.divider_line_id,
            R.id.default_browser_promo_menu_id,
            R.id.brave_news_id,
            R.id.request_brave_vpn_id,
            R.id.brave_customize_menu_id,
            R.id.exit_id,
        };
        assertMenuItemsAreEqual(modelList, expectedItems);
    }

    @Test
    @Config(qualifiers = "sw320dp")
    public void testBravePageMenuItems_TabGroupsDisabled_RemovesAddToGroup() {
        // With the "Enable tab groups" master switch off, the "Add to group" entry must be gone.
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_TAB_GROUPS_FEATURE_ENABLED, false);

        setUpMocksForPageMenu();
        when(mTab.getUrl()).thenReturn(JUnitTestGURLs.NTP_URL);
        when(mTab.isNativePage()).thenReturn(true);
        when(mNativePage.isPdf()).thenReturn(false);
        when(mTab.getNativePage()).thenReturn(mNativePage);
        doReturn(false)
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldShowTranslateMenuItem(any(Tab.class));

        assertEquals(MenuGroup.PAGE_MENU, mTabbedAppMenuPropertiesDelegate.getMenuGroup());
        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        // Same as testBravePageMenuItems_Ntp but with add_to_group_menu_id removed.
        Integer[] expectedItems = {
            R.id.new_tab_menu_id,
            R.id.new_incognito_tab_menu_id,
            R.id.divider_line_id,
            R.id.open_history_menu_id,
            R.id.downloads_menu_id,
            R.id.all_bookmarks_menu_id,
            R.id.brave_wallet_id,
            R.id.brave_leo_id,
            R.id.recent_tabs_menu_id,
            R.id.divider_line_id,
            R.id.preferences_id,
            R.id.divider_line_id,
            R.id.default_browser_promo_menu_id,
            R.id.brave_news_id,
            R.id.request_brave_vpn_id,
            R.id.brave_customize_menu_id,
            R.id.exit_id,
        };
        assertMenuItemsAreEqual(modelList, expectedItems);
    }

    @Test
    @Config(qualifiers = "sw320dp")
    public void testCustomizeMenu_TabGroupsEnabled_IncludesAddToGroup() {
        // Default state: the master switch is on, so the Customize menu offers "Add to group".
        MVCListAdapter.ModelList modelList =
                mTabbedAppMenuPropertiesDelegate.buildMainMenuModelListWithPolicy();
        assertTrue(menuContainsId(modelList, R.id.add_to_group_menu_id));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    public void testCustomizeMenu_TabGroupsDisabled_OmitsAddToGroup() {
        // With the master switch off, "Add to group" must not appear in the Customize menu list.
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_TAB_GROUPS_FEATURE_ENABLED, false);

        MVCListAdapter.ModelList modelList =
                mTabbedAppMenuPropertiesDelegate.buildMainMenuModelListWithPolicy();
        assertFalse(menuContainsId(modelList, R.id.add_to_group_menu_id));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testExtensionsItem_RegularPage_EnabledInOwnSection() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        when(mWebContents.getLastCommittedUrl()).thenReturn(JUnitTestGURLs.SEARCH_URL);

        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        int index = indexOfMenuId(modelList, R.id.brave_extensions_menu_id);
        assertTrue("Extensions item missing:" + getMenuTitles(modelList), index > 0);
        assertEquals(
                R.id.divider_line_id,
                modelList.get(index - 1).model.get(AppMenuItemProperties.MENU_ITEM_ID));
        assertEquals(
                R.id.divider_line_id,
                modelList.get(index + 1).model.get(AppMenuItemProperties.MENU_ITEM_ID));
        PropertyModel model = modelList.get(index).model;
        assertTrue(model.get(AppMenuItemProperties.ENABLED));
        assertNull(model.get(BraveExtensionsMenuItemViewBinder.SUBTITLE));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testExtensionsItem_InternalPage_DisabledWithSubtitle() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        // The visible URL is a regular site, but the committed page is internal.
        when(mWebContents.getLastCommittedUrl()).thenReturn(JUnitTestGURLs.CHROME_ABOUT);

        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        int index = indexOfMenuId(modelList, R.id.brave_extensions_menu_id);
        assertTrue("Extensions item missing:" + getMenuTitles(modelList), index >= 0);
        PropertyModel model = modelList.get(index).model;
        assertFalse(model.get(AppMenuItemProperties.ENABLED));
        assertEquals(
                ContextUtils.getApplicationContext()
                        .getString(R.string.brave_menu_extensions_unavailable_on_internal_pages),
                model.get(BraveExtensionsMenuItemViewBinder.SUBTITLE));
    }

    @Test
    @Config(qualifiers = "sw600dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testExtensionsItem_Tablet_NotShown() {
        // Tablets use the toolbar's extensions entry point instead.
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());

        assertFalse(
                menuContainsId(
                        mTabbedAppMenuPropertiesDelegate.getMenuItems(),
                        R.id.brave_extensions_menu_id));
        assertFalse(
                menuContainsId(
                        mTabbedAppMenuPropertiesDelegate.buildMainMenuModelListWithPolicy(),
                        R.id.brave_extensions_menu_id));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testRequestDesktopSite_WebStore_NotShown() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        when(mBraveAndroidExtensionsJniMock.areAllowed()).thenReturn(true);
        when(mWebContents.getLastCommittedUrl())
                .thenReturn(new GURL("https://chromewebstore.google.com/detail/abc"));

        assertFalse(
                menuContainsId(
                        mTabbedAppMenuPropertiesDelegate.getMenuItems(),
                        R.id.request_desktop_site_id));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testRequestDesktopSite_OtherSite_Shown() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        when(mWebContents.getLastCommittedUrl()).thenReturn(JUnitTestGURLs.EXAMPLE_URL);

        assertTrue(
                menuContainsId(
                        mTabbedAppMenuPropertiesDelegate.getMenuItems(),
                        R.id.request_desktop_site_id));
    }

    // The Brave flag is on, but a companion feature is off.
    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testRequestDesktopSite_WebStoreExtensionsNotAllowed_Shown() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        when(mBraveAndroidExtensionsJniMock.areAllowed()).thenReturn(false);
        when(mWebContents.getLastCommittedUrl())
                .thenReturn(new GURL("https://chromewebstore.google.com/detail/abc"));

        assertTrue(
                menuContainsId(
                        mTabbedAppMenuPropertiesDelegate.getMenuItems(),
                        R.id.request_desktop_site_id));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    public void testExtensionsItem_FeatureDisabled_NotShown() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());

        assertFalse(
                menuContainsId(
                        mTabbedAppMenuPropertiesDelegate.getMenuItems(),
                        R.id.brave_extensions_menu_id));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testCustomizeMenu_IncludesExtensions() {
        MVCListAdapter.ModelList modelList =
                mTabbedAppMenuPropertiesDelegate.buildMainMenuModelListWithPolicy();
        assertTrue(menuContainsId(modelList, R.id.brave_extensions_menu_id));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testPinnedExtensions_AddedAfterExtensionsInOrder() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        when(mWebContents.getLastCommittedUrl()).thenReturn(JUnitTestGURLs.SEARCH_URL);
        setUpPinnedExtensions("Alpha", "Beta");

        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        int index = indexOfMenuId(modelList, R.id.brave_extensions_menu_id);
        assertTrue("Extensions item missing:" + getMenuTitles(modelList), index >= 0);
        assertPinnedExtensionItem(modelList.get(index + 1).model, "action0", "Alpha");
        assertPinnedExtensionItem(modelList.get(index + 2).model, "action1", "Beta");
        assertEquals(
                R.id.divider_line_id,
                modelList.get(index + 3).model.get(AppMenuItemProperties.MENU_ITEM_ID));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testPinnedExtensions_InternalPage_Disabled() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        when(mWebContents.getLastCommittedUrl()).thenReturn(JUnitTestGURLs.CHROME_ABOUT);
        setUpPinnedExtensions("Alpha");

        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        int index = indexOfMenuId(modelList, R.id.brave_pinned_extension_menu_id);
        assertTrue("Pinned item missing:" + getMenuTitles(modelList), index >= 0);
        assertFalse(modelList.get(index).model.get(AppMenuItemProperties.ENABLED));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testPinnedExtensions_HiddenWithExtensionsItemByCustomizeMenu() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        when(mWebContents.getLastCommittedUrl()).thenReturn(JUnitTestGURLs.SEARCH_URL);
        setUpPinnedExtensions("Alpha");
        ChromeSharedPreferences.getInstance().writeBoolean(EXTENSIONS_ITEM_VISIBILITY_KEY, false);

        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        assertFalse(menuContainsId(modelList, R.id.brave_extensions_menu_id));
        assertFalse(menuContainsId(modelList, R.id.brave_pinned_extension_menu_id));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    public void testPinnedExtensions_FeatureDisabled_CoordinatorUntouched() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        mProvidedExtensionsMenuCoordinator = mExtensionsMenuCoordinator;

        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        assertFalse(menuContainsId(modelList, R.id.brave_pinned_extension_menu_id));
        verifyNoInteractions(mExtensionsMenuCoordinator);
    }

    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testPinnedExtensions_LongNameEllipsized() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        when(mWebContents.getLastCommittedUrl()).thenReturn(JUnitTestGURLs.SEARCH_URL);
        String longName = "Extension".repeat(100);
        setUpPinnedExtensions(longName);

        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        PropertyModel model =
                modelList.get(indexOfMenuId(modelList, R.id.brave_pinned_extension_menu_id)).model;
        String title = model.get(AppMenuItemProperties.TITLE).toString();
        // Robolectric's ellipsize cuts the text without adding the ellipsis.
        assertTrue("Title not ellipsized: " + title, title.length() < longName.length());
        assertEquals(longName, model.get(AppMenuItemProperties.TITLE_CONDENSED).toString());
    }

    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testPinnedExtensions_IconSetOnceLoaded() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        when(mWebContents.getLastCommittedUrl()).thenReturn(JUnitTestGURLs.SEARCH_URL);
        setUpPinnedExtensions("Alpha");

        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        PropertyModel model =
                modelList.get(indexOfMenuId(modelList, R.id.brave_pinned_extension_menu_id)).model;
        assertNull(model.get(AppMenuItemProperties.ICON));
        verify(mExtensionsMenuCoordinator)
                .setActionUpdatedListener(mActionUpdatedListenerCaptor.capture());
        when(mExtensionsMenuCoordinator.getActionIcon("action0"))
                .thenReturn(Bitmap.createBitmap(1, 1, Bitmap.Config.ARGB_8888));
        mActionUpdatedListenerCaptor.getValue().onResult("action0");
        assertNotNull(model.get(AppMenuItemProperties.ICON));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testPinnedExtensions_ActionIdKeptAfterDismiss() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        when(mWebContents.getLastCommittedUrl()).thenReturn(JUnitTestGURLs.SEARCH_URL);
        setUpPinnedExtensions("Alpha");

        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();
        // The menu is dismissed before the click is handled.
        mTabbedAppMenuPropertiesDelegate.onMenuDismissed();

        verify(mExtensionsMenuCoordinator).setActionUpdatedListener(null);
        assertPinnedExtensionItem(
                modelList.get(indexOfMenuId(modelList, R.id.brave_pinned_extension_menu_id)).model,
                "action0",
                "Alpha");
    }

    private class ExtensionsProviderContext extends ContextThemeWrapper
            implements BraveExtensionsMenuCoordinator.Provider {
        ExtensionsProviderContext() {
            super(ContextUtils.getApplicationContext(), R.style.Theme_BrowserUI_DayNight);
        }

        @Override
        public @Nullable BraveExtensionsMenuCoordinator getExtensionsMenuCoordinator() {
            return mProvidedExtensionsMenuCoordinator;
        }
    }

    // Pins actions "action0", "action1", ... with the given names.
    private void setUpPinnedExtensions(String... names) {
        mProvidedExtensionsMenuCoordinator = mExtensionsMenuCoordinator;
        String[] actionIds = new String[names.length];
        for (int i = 0; i < names.length; i++) {
            actionIds[i] = "action" + i;
            when(mExtensionsMenuCoordinator.getActionName(actionIds[i])).thenReturn(names[i]);
        }
        when(mExtensionsMenuCoordinator.getPinnedActionIds()).thenReturn(actionIds);
    }

    private void assertPinnedExtensionItem(PropertyModel model, String actionId, String name) {
        assertEquals(
                R.id.brave_pinned_extension_menu_id,
                (int) model.get(AppMenuItemProperties.MENU_ITEM_ID));
        assertEquals(name, model.get(AppMenuItemProperties.TITLE).toString());
        Bundle bundle = mTabbedAppMenuPropertiesDelegate.getBundleForMenuItem(model);
        assertNotNull(bundle);
        assertEquals(
                actionId,
                bundle.getString(
                        BraveTabbedAppMenuPropertiesDelegate.EXTENSION_ACTION_ID_BUNDLE_KEY));
    }

    private static int indexOfMenuId(MVCListAdapter.ModelList modelList, int menuItemId) {
        for (int i = 0; i < modelList.size(); i++) {
            PropertyModel model = modelList.get(i).model;
            if (model.containsKey(AppMenuItemProperties.MENU_ITEM_ID)
                    && model.get(AppMenuItemProperties.MENU_ITEM_ID) == menuItemId) {
                return i;
            }
        }
        return -1;
    }

    private static boolean menuContainsId(MVCListAdapter.ModelList modelList, int menuItemId) {
        for (MVCListAdapter.ListItem item : modelList) {
            if (item.model.containsKey(AppMenuItemProperties.MENU_ITEM_ID)
                    && item.model.get(AppMenuItemProperties.MENU_ITEM_ID) == menuItemId) {
                return true;
            }
        }
        return false;
    }

    @Test
    @Config(qualifiers = "sw320dp")
    public void testBravePageMenuItems_RegularPage() {
        setUpMocksForPageMenu();
        setMenuOptions(
                new MenuOptions()
                        .withShowTranslate()
                        .withShowAddToHomeScreen()
                        .withAutoDarkEnabled());

        assertEquals(MenuGroup.PAGE_MENU, mTabbedAppMenuPropertiesDelegate.getMenuGroup());
        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        assertTrue(ChromeFeatureList.sAndroidPageInfoAsAppMenuItem.isEnabled());

        List<Integer> expectedItems = new ArrayList<>();

        expectedItems.add(R.id.new_tab_menu_id);
        expectedItems.add(R.id.new_incognito_tab_menu_id);
        expectedItems.add(R.id.add_to_group_menu_id);
        expectedItems.add(R.id.divider_line_id);
        expectedItems.add(R.id.open_history_menu_id);
        expectedItems.add(R.id.info_menu_id);
        expectedItems.add(R.id.page_info_divider_line_id);
        expectedItems.add(R.id.downloads_menu_id);
        expectedItems.add(R.id.all_bookmarks_menu_id);
        expectedItems.add(R.id.brave_wallet_id);
        expectedItems.add(R.id.brave_leo_id);
        expectedItems.add(R.id.recent_tabs_menu_id);
        expectedItems.add(R.id.divider_line_id);
        expectedItems.add(R.id.find_in_page_id);
        expectedItems.add(R.id.translate_id);
        expectedItems.add(R.id.reader_mode_menu_id);
        expectedItems.add(R.id.universal_install);
        expectedItems.add(R.id.request_desktop_site_id);
        expectedItems.add(R.id.auto_dark_web_contents_id);
        expectedItems.add(R.id.divider_line_id);
        expectedItems.add(R.id.preferences_id);
        expectedItems.add(R.id.divider_line_id);
        expectedItems.add(R.id.default_browser_promo_menu_id);
        expectedItems.add(R.id.brave_news_id);
        expectedItems.add(R.id.request_brave_vpn_id);
        expectedItems.add(R.id.brave_customize_menu_id);
        expectedItems.add(R.id.exit_id);

        assertMenuItemsAreEqual(modelList, expectedItems.toArray(new Integer[0]));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    public void testBraveIconRowItems() {
        setUpMocksForPageMenu();
        setMenuOptions(new MenuOptions());
        doReturn(true).when(mTabbedAppMenuPropertiesDelegate).shouldShowIconRow();

        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        List<Integer> iconIds = new ArrayList<>();
        for (MVCListAdapter.ListItem item : modelList) {
            Integer itemId = item.model.get(AppMenuItemProperties.MENU_ITEM_ID);
            if (itemId == null || itemId != R.id.icon_row_menu_id) continue;
            for (MVCListAdapter.ListItem icon :
                    item.model.get(AppMenuItemProperties.ADDITIONAL_ICONS)) {
                iconIds.add(icon.model.get(AppMenuItemProperties.MENU_ITEM_ID));
            }
        }

        // Brave shows share instead of back, and the row renders five icons at most.
        assertThat(
                "Icon row items were: " + iconIds,
                iconIds,
                Matchers.contains(
                        R.id.forward_menu_id,
                        R.id.bookmark_this_page_id,
                        R.id.offline_page_id,
                        R.id.share_menu_id,
                        R.id.reload_menu_id));
    }

    @Test
    @Config(qualifiers = "sw320dp")
    public void testBravePageMenuItems_FeaturesDisabledByPolicy() {
        setUpMocksForPageMenu();
        when(mTab.getUrl()).thenReturn(JUnitTestGURLs.NTP_URL);
        when(mTab.isNativePage()).thenReturn(true);
        when(mNativePage.isPdf()).thenReturn(false);
        when(mTab.getNativePage()).thenReturn(mNativePage);
        doReturn(false)
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldShowTranslateMenuItem(any(Tab.class));

        // Set features as disabled by policy via UserPrefs
        // News: BRAVE_NEWS_DISABLED_BY_POLICY = true means disabled
        when(mPrefService.isManagedPreference(BravePref.BRAVE_NEWS_DISABLED_BY_POLICY))
                .thenReturn(true);
        when(mPrefService.getBoolean(BravePref.BRAVE_NEWS_DISABLED_BY_POLICY)).thenReturn(true);
        // Leo: ENABLED_BY_POLICY = false means disabled (inverted)
        when(mPrefService.isManagedPreference(BravePref.ENABLED_BY_POLICY)).thenReturn(true);
        when(mPrefService.getBoolean(BravePref.ENABLED_BY_POLICY)).thenReturn(false);
        // Rewards: DISABLED_BY_POLICY = true means disabled
        when(mPrefService.isManagedPreference(BravePref.DISABLED_BY_POLICY)).thenReturn(true);
        when(mPrefService.getBoolean(BravePref.DISABLED_BY_POLICY)).thenReturn(true);
        // VPN: MANAGED_BRAVE_VPN_DISABLED = true means disabled
        when(mPrefService.isManagedPreference(BravePref.MANAGED_BRAVE_VPN_DISABLED))
                .thenReturn(true);
        when(mPrefService.getBoolean(BravePref.MANAGED_BRAVE_VPN_DISABLED)).thenReturn(true);
        // Wallet: BRAVE_WALLET_DISABLED_BY_POLICY = true means disabled
        when(mPrefService.isManagedPreference(BravePref.BRAVE_WALLET_DISABLED_BY_POLICY))
                .thenReturn(true);
        when(mPrefService.getBoolean(BravePref.BRAVE_WALLET_DISABLED_BY_POLICY)).thenReturn(true);

        assertEquals(MenuGroup.PAGE_MENU, mTabbedAppMenuPropertiesDelegate.getMenuGroup());
        MVCListAdapter.ModelList modelList = mTabbedAppMenuPropertiesDelegate.getMenuItems();

        // Policy-disabled items should NOT be in the menu
        Integer[] expectedItems = {
            R.id.new_tab_menu_id,
            R.id.new_incognito_tab_menu_id,
            R.id.add_to_group_menu_id,
            R.id.divider_line_id,
            R.id.open_history_menu_id,
            // info_menu_id and page_info_divider_line_id are not shown on NTP
            // (shouldShowPageInfoItem returns false for NTP pages).
            R.id.downloads_menu_id,
            R.id.all_bookmarks_menu_id,
            // R.id.brave_wallet_id is NOT included - disabled by policy
            // R.id.brave_leo_id is NOT included - disabled by policy
            // R.id.brave_rewards_id is NOT included - disabled by policy
            R.id.recent_tabs_menu_id,
            R.id.divider_line_id,
            R.id.preferences_id,
            R.id.divider_line_id,
            R.id.default_browser_promo_menu_id,
            // R.id.brave_news_id is NOT included - disabled by policy
            // R.id.request_brave_vpn_id is NOT included - disabled by policy
            R.id.brave_customize_menu_id,
            R.id.exit_id,
        };
        assertMenuItemsAreEqual(modelList, expectedItems);
    }

    private void setUpMocksForPageMenu() {
        mActivityTabProvider.setForTesting(mTab);
        when(mLayoutStateProvider.isLayoutVisible(LayoutType.HUB)).thenReturn(false);
        doReturn(false)
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldCheckBookmarkStar(any(Tab.class));
        doReturn(false)
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldEnableDownloadPage(any(Tab.class));
        doReturn(false)
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldShowManagedByMenuItem(any(Tab.class));
        doReturn(true)
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldShowAutoDarkItem(any(Tab.class), eq(false));
        doReturn(false)
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldShowAutoDarkItem(any(Tab.class), eq(true));
        doReturn(false)
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldShowContentFilterHelpCenterMenuItem();

        setUpIncognitoMocks();
    }

    private String getMenuTitles(MVCListAdapter.ModelList modelList) {
        StringBuilder items = new StringBuilder();
        for (MVCListAdapter.ListItem item : modelList) {
            CharSequence title =
                    item.model.containsKey(AppMenuItemProperties.TITLE)
                            ? item.model.get(AppMenuItemProperties.TITLE)
                            : null;
            if (title == null) {
                if (item.type == AppMenuHandler.AppMenuItemType.BUTTON_ROW) {
                    title = "Icon Row";
                } else if (item.type == AppMenuHandler.AppMenuItemType.DIVIDER) {
                    title = "Divider";
                }
            }
            items.append("\n")
                    .append(title)
                    .append(":")
                    .append(item.model.get(AppMenuItemProperties.MENU_ITEM_ID));
        }
        return items.toString();
    }

    /** Options for tests that control how Menu is being rendered. */
    // Suppressed warnings for withShowUpdate / withShowPaintPreview / withNativePage
    // as we may want to use it when will expand the tests
    @SuppressWarnings("UnusedMethod")
    private static class MenuOptions {
        private boolean mIsNativePage;
        private boolean mShowTranslate;
        private boolean mShowUpdate;
        private boolean mShowMoveToOtherWindow;
        private boolean mShowAddToHomeScreen;
        private boolean mShowPaintPreview;
        private boolean mIsAutoDarkEnabled;

        protected boolean isNativePage() {
            return mIsNativePage;
        }

        protected boolean showTranslate() {
            return mShowTranslate;
        }

        protected boolean showUpdate() {
            return mShowUpdate;
        }

        protected boolean showMoveToOtherWindow() {
            return mShowMoveToOtherWindow;
        }

        protected boolean showPaintPreview() {
            return mShowPaintPreview;
        }

        protected boolean isAutoDarkEnabled() {
            return mIsAutoDarkEnabled;
        }

        protected MenuOptions setShowTranslate(boolean state) {
            mShowTranslate = state;
            return this;
        }

        protected MenuOptions setShowAddToHomeScreen(boolean state) {
            mShowAddToHomeScreen = state;
            return this;
        }

        protected MenuOptions setAutoDarkEnabled(boolean state) {
            mIsAutoDarkEnabled = state;
            return this;
        }

        protected MenuOptions withShowTranslate() {
            return setShowTranslate(true);
        }

        protected MenuOptions withShowAddToHomeScreen() {
            return setShowAddToHomeScreen(true);
        }

        protected MenuOptions withAutoDarkEnabled() {
            return setAutoDarkEnabled(true);
        }
    }

    private void setMenuOptions(MenuOptions options) {
        when(mTab.getUrl()).thenReturn(JUnitTestGURLs.SEARCH_URL);
        when(mTab.isNativePage()).thenReturn(options.isNativePage());
        doReturn(options.showTranslate())
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldShowTranslateMenuItem(any(Tab.class));
        doReturn(options.showUpdate())
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldShowUpdateMenuItem();
        doReturn(options.showMoveToOtherWindow())
                .when(mTabbedAppMenuPropertiesDelegate)
                .shouldShowMoveToOtherWindow();
        doReturn(options.showPaintPreview())
                .when(mSaveAndShareItemBuilder)
                .shouldShowPaintPreview(anyBoolean(), any(Tab.class));

        when(mWebsitePreferenceBridgeJniMock.getContentSetting(any(), anyInt(), any(), any()))
                .thenReturn(
                        options.isAutoDarkEnabled()
                                ? ContentSetting.DEFAULT
                                : ContentSetting.BLOCK);
    }
}
