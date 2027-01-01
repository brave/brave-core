/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import static org.chromium.base.ThreadUtils.runOnUiThread;
import static org.chromium.build.NullUtil.assertNonNull;
import static org.chromium.build.NullUtil.assumeNonNull;
import static org.chromium.ui.base.ViewUtils.dpToPx;
import static org.chromium.ui.base.ViewUtils.getRelativeLayoutPosition;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.Point;
import android.graphics.drawable.BitmapDrawable;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.util.AttributeSet;
import android.view.Display;
import android.view.GestureDetector;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewStub;
import android.view.ViewTreeObserver;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import androidx.recyclerview.widget.RecyclerView.OnItemTouchListener;
import androidx.recyclerview.widget.SimpleItemAnimator;

import com.bumptech.glide.Glide;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.ContextUtils;
import org.chromium.base.Log;
import org.chromium.base.ThreadUtils;
import org.chromium.base.task.AsyncTask;
import org.chromium.base.task.PostTask;
import org.chromium.base.task.TaskTraits;
import org.chromium.brave_news.mojom.BraveNewsController;
import org.chromium.brave_news.mojom.CardType;
import org.chromium.brave_news.mojom.Feed;
import org.chromium.brave_news.mojom.FeedItem;
import org.chromium.brave_news.mojom.FeedPage;
import org.chromium.brave_news.mojom.FeedPageItem;
import org.chromium.build.annotations.EnsuresNonNull;
import org.chromium.build.annotations.Initializer;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.BraveRewardsHelper;
import org.chromium.chrome.browser.app.BraveActivity;
import org.chromium.chrome.browser.brave_news.BraveNewsControllerFactory;
import org.chromium.chrome.browser.brave_news.BraveNewsUtils;
import org.chromium.chrome.browser.brave_news.CardBuilderFeedCard;
import org.chromium.chrome.browser.brave_news.LinearLayoutManagerWrapper;
import org.chromium.chrome.browser.brave_news.models.FeedItemCard;
import org.chromium.chrome.browser.brave_news.models.FeedItemsCard;
import org.chromium.chrome.browser.brave_stats.BraveStatsUtil;
import org.chromium.chrome.browser.custom_layout.popup_window_tooltip.PopupWindowTooltip;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.ntp_background_images.NTPBackgroundImagesBridge;
import org.chromium.chrome.browser.ntp_background_images.model.NTPImage;
import org.chromium.chrome.browser.ntp_background_images.model.SponsoredTab;
import org.chromium.chrome.browser.ntp_background_images.model.Wallpaper;
import org.chromium.chrome.browser.ntp_background_images.util.FetchWallpaperWorkerTask;
import org.chromium.chrome.browser.ntp_background_images.util.NTPImageUtil;
import org.chromium.chrome.browser.onboarding.OnboardingPrefManager;
import org.chromium.chrome.browser.preferences.BravePref;
import org.chromium.chrome.browser.preferences.BravePrefServiceBridge;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.rate.RateUtils;
import org.chromium.chrome.browser.settings.BackgroundImagesPreferences;
import org.chromium.chrome.browser.settings.BraveNewsPreferencesV2;
import org.chromium.chrome.browser.settings.SettingsNavigationFactory;
import org.chromium.chrome.browser.suggestions.tile.BraveMostVisitedTilesLayoutBase;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab.TabAttributes;
import org.chromium.chrome.browser.tab.TabObserver;
import org.chromium.chrome.browser.tabmodel.TabModelSelector;
import org.chromium.chrome.browser.tabmodel.TabModelUtils;
import org.chromium.components.browser_ui.settings.SettingsNavigation;
import org.chromium.components.browser_ui.styles.SemanticColorUtils;
import org.chromium.components.user_prefs.UserPrefs;
import org.chromium.mojo.bindings.ConnectionErrorHandler;
import org.chromium.mojo.system.MojoException;
import org.chromium.ui.base.WindowAndroid;
import org.chromium.url.GURL;

import java.util.ArrayList;
import java.util.List;
import java.util.UUID;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.function.Supplier;

@SuppressWarnings("UseSharedPreferencesManagerFromChromeCheck")
@NullMarked
public class BraveNewTabPageLayout extends NewTabPageLayout
        implements ConnectionErrorHandler, OnBraveNtpListener {
    private static final String TAG = "BraveNewTabPage";

    private static final int HOUR_MS = 3_600_000;

    private static final long TOOLTIP_FADE_OUT_DURATION_MS = 300;

    private @Nullable ViewGroup mMvTilesContainerLayout;

    // Own members.
    private WindowAndroid mWindowAndroid;

    private @Nullable ImageView mBgImageView;
    private @Nullable SponsoredRichMediaWebView mSponsoredRichMediaWebView;
    private @Nullable FrameLayout mBackgroundSponsoredRichMediaView;

    // Own members
    private @Nullable Profile mProfile;

    private @Nullable SponsoredTab mSponsoredTab;
    private @Nullable BitmapDrawable mImageDrawable;

    private @Nullable FetchWallpaperWorkerTask mWorkerTask;
    private boolean mIsFromBottomSheet;
    private @Nullable NTPBackgroundImagesBridge mNTPBackgroundImagesBridge;

    private @Nullable Tab mTab;
    private Activity mActivity;

    private @Nullable BraveNtpAdapter mNtpAdapter;
    private @Nullable Bitmap mSponsoredLogo;
    private @Nullable Wallpaper mWallpaper;

    private @Nullable NewTabTakeoverDisclosureTooltipController mDisclosureTooltipController;
    private boolean mShouldAutoDisplayNewTabTakeoverDisclosureTooltip;
    private @Nullable TabObserver mTabObserver;
    private NTPBackgroundImagesBridge.@Nullable NTPBackgroundImageServiceObserver
            mBackgroundImagesObserver;

    private @Nullable PopupWindowTooltip mTopSitesTooltip;
    private boolean mTopSitesTooltipScrolledAway;
    private ViewTreeObserver.@Nullable OnGlobalLayoutListener mTopSitesVisibilityListener;
    private ViewTreeObserver.@Nullable OnGlobalLayoutListener mTopSitesTooltipCheckListener;

    private CopyOnWriteArrayList<FeedItemsCard> mNewsItemsFeedCard =
            new CopyOnWriteArrayList<FeedItemsCard>();
    private @Nullable RecyclerView mRecyclerView;
    private @Nullable LinearLayout mNewsSettingsBar;
    private @Nullable LinearLayout mNewContentLayout;
    private @Nullable TextView mNewContentText;
    private @Nullable ProgressBar mNewContentProgressBar;

    private @Nullable NTPImage mNtpImageGlobal;
    private @Nullable BraveNewsController mBraveNewsController;

    private int mPrevVisibleNewsCardPosition = -1;
    private int mNewsSessionCardViews;
    private String mFeedHash;
    private SharedPreferences.@Nullable OnSharedPreferenceChangeListener mPreferenceListener;
    private boolean mIsTopSitesEnabled;
    private boolean mIsBraveStatsEnabled;
    private boolean mIsDisplayNewsFeed;
    private boolean mIsDisplayNewsOptin;
    private long mNewsFeedLastViewTime;
    private ViewTreeObserver.@Nullable OnGlobalLayoutListener mBgImageViewOnGlobalLayoutListener;
    // The image the layout listener below should fetch for, kept up to date on every
    // setBackgroundImage() call since the listener itself is only ever created once (see there).
    private @Nullable NTPImage mPendingBackgroundImage;

    private @Nullable NewTabTakeoverSafeAreaReporter mSafeAreaReporter;

    private static final int SHOW_BRAVE_RATE_ENTRY_AT = 10; // 10th row

    public BraveNewTabPageLayout(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    protected void updateTileGridPlaceholderVisibility() {
        // This function is kept empty to avoid placeholder implementation
    }

    @Override
    public void checkForBraveStats() {
        if (OnboardingPrefManager.getInstance().isBraveStatsEnabled()) {
            BraveStatsUtil.showBraveStats();
        } else {
            ((BraveActivity) mActivity).showOnboardingV2(false);
        }
    }

    @EnsuresNonNull({"mMvTilesContainerLayout"})
    protected void initializeSiteSectionView() {
        mMvTilesContainerLayout =
                (ViewGroup) ((ViewStub) findViewById(R.id.mv_tiles_layout_stub)).inflate();
        mMvTilesContainerLayout.setPadding(0, 0, 0, 0);
        mMvTilesContainerLayout.setVisibility(View.VISIBLE);

        mMvTilesContainerLayout.post(
                new Runnable() {
                    @Override
                    public void run() {
                        assumeNonNull(mMvTilesContainerLayout);
                        mMvTilesContainerLayout.addOnLayoutChangeListener(
                                (View view,
                                        int left,
                                        int top,
                                        int right,
                                        int bottom,
                                        int oldLeft,
                                        int oldTop,
                                        int oldRight,
                                        int oldBottom) -> {
                                    int oldHeight = oldBottom - oldTop;
                                    int newHeight = bottom - top;

                                    if (oldHeight != newHeight
                                            && mIsTopSitesEnabled
                                            && mNtpAdapter != null) {
                                        new Handler(Looper.getMainLooper())
                                                .post(
                                                        () -> {
                                                            assertNonNull(mNtpAdapter);
                                                            mNtpAdapter.notifyItemRangeChanged(
                                                                    mNtpAdapter.getStatsCount(),
                                                                    mNtpAdapter.getNewContentCount()
                                                                            + 2);
                                                        });
                                    }
                                });
                    }
                });

        // The page contents are initially hidden; otherwise they'll be drawn centered on the
        // page before the tiles are available and then jump upwards to make space once the
        // tiles are available.
        if (getVisibility() != View.VISIBLE) setVisibility(View.VISIBLE);
    }

    // mMvTilesContainerLayout is detached from the NTP layout tree and adopted as a
    // RecyclerView item (see BraveNtpAdapter#onCreateViewHolder), so it is only actually
    // laid out/shown some time after this NTP attaches to the window (on first creation) or
    // re-attaches (e.g. returning from the tab switcher) - never synchronously within
    // onAttachedToWindow() itself. mRecyclerView stays validly attached across those
    // transitions, so its ViewTreeObserver is used to wait for that to happen.
    private void scheduleTopSitesTooltipCheck() {
        assumeNonNull(mRecyclerView);
        mTopSitesTooltipCheckListener =
                new ViewTreeObserver.OnGlobalLayoutListener() {
                    @Override
                    public void onGlobalLayout() {
                        assumeNonNull(mMvTilesContainerLayout);
                        if (!mMvTilesContainerLayout.isShown()) return;
                        assumeNonNull(mRecyclerView);
                        mRecyclerView.getViewTreeObserver().removeOnGlobalLayoutListener(this);
                        mTopSitesTooltipCheckListener = null;
                        maybeShowTopSitesTooltip();
                    }
                };
        mRecyclerView
                .getViewTreeObserver()
                .addOnGlobalLayoutListener(mTopSitesTooltipCheckListener);
    }

    // The tooltip explains switching to "frequently visited", so it is pointless to show if
    // that mode would be empty (e.g. a fresh install with no browsing history yet). Only
    // applies to frequent mode: if the user has switched to shortcuts mode, this gate doesn't
    // apply. mMvTilesContainerLayout's single child is the actual tile row
    // (BraveMostVisitedTilesLayoutBase); its child count reflects whatever is currently
    // rendered, which - in frequent mode - is exactly the frequent tiles, since the "Add new"
    // button only shows in shortcuts mode.
    private boolean isFrequentModeEmpty() {
        if (NtpUtil.getTopSitesDisplayMode() != NtpUtil.TOP_SITES_MODE_FREQUENT) {
            return false;
        }
        assumeNonNull(mMvTilesContainerLayout);
        if (mMvTilesContainerLayout.getChildCount() == 0) {
            return true;
        }
        View tileRow = mMvTilesContainerLayout.getChildAt(0);
        return !(tileRow instanceof ViewGroup) || ((ViewGroup) tileRow).getChildCount() == 0;
    }

    private boolean isTopSitesTooltipDismissed() {
        return ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_NTP_TOP_SITES_TOOLTIP_DISMISSED, false);
    }

    private void setTopSitesTooltipDismissed() {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_NTP_TOP_SITES_TOOLTIP_DISMISSED, true);
    }

    private static boolean shouldDisplayRecapBanner() {
        return ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_RECAP)
                && !ChromeSharedPreferences.getInstance()
                        .readBoolean(BravePreferenceKeys.BRAVE_NTP_RECAP_BANNER_DISMISSED, false);
    }

    private void maybeShowTopSitesTooltip() {
        assumeNonNull(mMvTilesContainerLayout);
        if ((mTopSitesTooltip != null && !mTopSitesTooltip.isDismissed())
                || !NtpUtil.shouldDisplayTopSites()
                || isTopSitesTooltipDismissed()
                || mTopSitesTooltipScrolledAway
                || !mMvTilesContainerLayout.isShown()
                || isFrequentModeEmpty()) {
            return;
        }

        mTopSitesTooltip =
                new PopupWindowTooltip.Builder(getContext())
                        .anchorView(mMvTilesContainerLayout)
                        .arrowColor(SemanticColorUtils.getColorSurfaceContainerLowest(getContext()))
                        .arrowWidth(dpToPx(getContext(), 16))
                        .arrowHeight(dpToPx(getContext(), 8))
                        .gravity(Gravity.BOTTOM)
                        .margin(0f)
                        .dismissOnOutsideTouch(false)
                        .dismissOnInsideTouch(false)
                        .backgroundDimDisabled(true)
                        .padding((float) dpToPx(getContext(), 16))
                        .setWidth(mMvTilesContainerLayout.getWidth())
                        .contentView(R.layout.brave_top_sites_tooltip_layout)
                        .build();

        View closeButton = mTopSitesTooltip.findViewById(R.id.top_sites_tooltip_close);
        closeButton.setOnClickListener(
                v -> {
                    assumeNonNull(mTopSitesTooltip);
                    mTopSitesTooltip.dismiss();
                    setTopSitesTooltipDismissed();
                });

        mTopSitesTooltip.show();
    }

    // Called from BraveToolbarManager.onUrlFocusChange() - the tooltip is a floating popup, not
    // part of the NTP's own view hierarchy, so it does not participate in the omnibox-focus
    // animation that fades/hides the rest of the NTP content and must be dismissed explicitly.
    public void dismissTopSitesTooltip() {
        if (mTopSitesTooltip != null) {
            mTopSitesTooltip.dismiss();
        }
    }

    // On wide/tablet screens, cap the single RecyclerView that hosts the stats, favorites
    // and Brave News items (see BraveNtpAdapter) to match the Figma spec's 640dp max-width
    // for NTP widgets, same as upstream NewTabPageLayout.onMeasure() does for the search
    // box via NewTabPageCoordinator.unifyElementWidths(). Mutating the LayoutParams here,
    // before super.onMeasure() runs the LinearLayout's own measure pass, lets the change
    // take effect in the same pass. Centering is done with explicit equal side margins
    // rather than relying on the root's gravity="center", which doesn't reliably apply
    // per-child horizontal centering to a match_parent RecyclerView here.
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        if (mRecyclerView != null) {
            int width = MeasureSpec.getSize(widthMeasureSpec);
            int maxWidth =
                    getResources().getDimensionPixelSize(R.dimen.ntp_recycler_view_max_width);
            int targetWidth = Math.min(width, maxWidth);
            ViewGroup.MarginLayoutParams params =
                    (ViewGroup.MarginLayoutParams) mRecyclerView.getLayoutParams();
            params.width = targetWidth;
            int sideMargin = (width - targetWidth) / 2;
            params.leftMargin = sideMargin;
            params.rightMargin = sideMargin;
        }
        super.onMeasure(widthMeasureSpec, heightMeasureSpec);
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();

        if (mSponsoredTab == null) {
            initilizeSponsoredTab();
        }
        getAndShowNTPImage();
        addTabObserver();
        addBackgroundImagesObserver();

        if (OnboardingPrefManager.getInstance().isFromNotification()) {
            ((BraveActivity) mActivity).showOnboardingV2(false);
            OnboardingPrefManager.getInstance().setFromNotification(false);
        }

        mIsDisplayNewsOptin = BraveNewsUtils.shouldDisplayNewsOptin(mProfile);
        mIsDisplayNewsFeed = BraveNewsUtils.shouldDisplayNewsFeed(mProfile);

        initPreferenceObserver();
        if (mPreferenceListener != null) {
            ContextUtils.getAppSharedPreferences()
                    .registerOnSharedPreferenceChangeListener(mPreferenceListener);
        }
        setNtpViews();

        // Show recent tabs dialog for variants B, C, and D if NTP was shown after inactivity
        if (shouldShowRecentTabsSnackbar()) {
            showRecentTabsSnackbar();
        }

        if (mMvTilesContainerLayout != null) {
            scheduleTopSitesTooltipCheck();
            registerTopSitesVisibilityListener();
        }
    }

    // Collapses the whole tile row when frequent mode has no sites to show (e.g. a fresh
    // install with no browsing history, or a mode switch into an equally-empty frequent list -
    // see the TileGroup.PendingChanges.isUserTriggered plaster for why that now reliably
    // re-renders). ViewTreeObserver is tied to window attachment, not just parent-child
    // relationships, so a listener registered on mRecyclerView's observer before a
    // detach/reattach (e.g. a tab-switcher round-trip) can go stale - re-registered fresh on
    // every onAttachedToWindow() and removed on onDetachedFromWindow(), mirroring
    // scheduleTopSitesTooltipCheck()'s same reasoning.
    private void registerTopSitesVisibilityListener() {
        assumeNonNull(mRecyclerView);
        mTopSitesVisibilityListener =
                () -> {
                    if (mMvTilesContainerLayout == null) return;
                    boolean isEmpty = isFrequentModeEmpty();
                    mMvTilesContainerLayout.setVisibility(isEmpty ? View.GONE : View.VISIBLE);
                    if (isEmpty && mTopSitesTooltip != null) {
                        mTopSitesTooltip.dismiss();
                    }
                };
        mRecyclerView.getViewTreeObserver().addOnGlobalLayoutListener(mTopSitesVisibilityListener);
    }

    @SuppressLint("ClickableViewAccessibility")
    private void setNtpViews() {
        mNewsSettingsBar = findViewById(R.id.news_settings_bar);
        // to make sure that tap on the settings bar doesn't go through and
        // trigger the article view
        mNewsSettingsBar.setOnClickListener(view -> {});

        // Double tap on the settings bar to scroll back up
        mNewsSettingsBar.setOnTouchListener(
                new OnTouchListener() {
                    private final GestureDetector mGestureDetector =
                            new GestureDetector(
                                    mActivity,
                                    new GestureDetector.SimpleOnGestureListener() {
                                        @Override
                                        public boolean onDoubleTap(MotionEvent e) {
                                            assertNonNull(mRecyclerView);
                                            mRecyclerView.smoothScrollToPosition(0);
                                            return super.onDoubleTap(e);
                                        }
                                    });

                    @Override
                    public boolean onTouch(View v, MotionEvent event) {
                        mGestureDetector.onTouchEvent(event);
                        return true;
                    }
                });
        mNewContentLayout = findViewById(R.id.news_load_new_content);
        mNewContentText = findViewById(R.id.new_content_button_text);
        mNewContentProgressBar = findViewById(R.id.new_content_loading_spinner);
        mNewContentLayout.setOnClickListener(
                view -> {
                    loadNewContent();
                });
        ImageView ivNewsSettings = findViewById(R.id.news_settings_button);
        ivNewsSettings.setOnClickListener(
                view -> {
                    SettingsNavigation settingsLauncher =
                            SettingsNavigationFactory.createSettingsNavigation();
                    settingsLauncher.startSettings(getContext(), BraveNewsPreferencesV2.class);
                });

        mRecyclerView = findViewById(R.id.recyclerview);
        LinearLayoutManagerWrapper linearLayoutManager =
                new LinearLayoutManagerWrapper(mActivity, LinearLayoutManager.VERTICAL, false);
        mRecyclerView.setLayoutManager(linearLayoutManager);
        mRecyclerView.post(
                new Runnable() {
                    @Override
                    public void run() {
                        setNtpRecyclerView(linearLayoutManager);
                    }
                });
    }

    private void setNtpRecyclerView(LinearLayoutManager linearLayoutManager) {
        assertNonNull(mRecyclerView);

        mIsTopSitesEnabled = NtpUtil.shouldDisplayTopSites();
        mIsBraveStatsEnabled = NtpUtil.shouldDisplayBraveStats();

        if (mNtpAdapter == null) {
            if (mActivity != null && !mActivity.isDestroyed() && !mActivity.isFinishing()) {
                Profile profile = assertNonNull(mProfile);
                mNtpAdapter =
                        new BraveNtpAdapter(
                                mActivity,
                                profile,
                                UserPrefs.get(profile),
                                this,
                                Glide.with(mActivity),
                                mNewsItemsFeedCard,
                                mBraveNewsController,
                                mMvTilesContainerLayout,
                                mNtpImageGlobal,
                                mSponsoredTab,
                                mWallpaper,
                                mSponsoredLogo,
                                mNTPBackgroundImagesBridge,
                                false,
                                mRecyclerView.getHeight(),
                                mIsTopSitesEnabled,
                                mIsBraveStatsEnabled,
                                mIsDisplayNewsFeed,
                                mIsDisplayNewsOptin);
                if (mDisclosureTooltipController != null) {
                    mNtpAdapter.setNewTabTakeoverDisclosureVisible(true);
                }
                mNtpAdapter.setRecapBannerVisible(shouldDisplayRecapBanner());
                mRecyclerView.setAdapter(mNtpAdapter);

                if (mRecyclerView.getItemAnimator() != null) {
                    RecyclerView.ItemAnimator itemAnimator = mRecyclerView.getItemAnimator();
                    if (itemAnimator instanceof SimpleItemAnimator) {
                        SimpleItemAnimator simpleItemAnimator = (SimpleItemAnimator) itemAnimator;
                        simpleItemAnimator.setSupportsChangeAnimations(false);
                    }
                }
            }
        } else {
            mNtpAdapter.setRecyclerViewHeight(mRecyclerView.getHeight());
            mNtpAdapter.setTopSitesEnabled(mIsTopSitesEnabled);
            mNtpAdapter.setBraveStatsEnabled(mIsBraveStatsEnabled);
            mNtpAdapter.setRecapBannerVisible(shouldDisplayRecapBanner());
            mNtpAdapter.setDisplayNewsFeed(mIsDisplayNewsFeed);
        }

        if (mNtpAdapter == null) return;

        // The height read above can be stale, e.g. when the activity is recreated behind Settings
        // for a bottom bar toggle, and it sets how far down the news feed starts.
        mRecyclerView.addOnLayoutChangeListener(
                (View view,
                        int left,
                        int top,
                        int right,
                        int bottom,
                        int oldLeft,
                        int oldTop,
                        int oldRight,
                        int oldBottom) -> {
                    int newHeight = bottom - top;
                    if (newHeight <= 0 || newHeight == oldBottom - oldTop) return;
                    view.post(
                            () -> {
                                if (mNtpAdapter != null) {
                                    mNtpAdapter.setRecyclerViewHeight(newHeight);
                                }
                            });
                });

        if (mIsDisplayNewsFeed) {
            try {
                boolean isFeedLoaded = BraveActivity.getBraveActivity().isLoadedFeed();
                boolean isFromNewTab = BraveActivity.getBraveActivity().isComesFromNewTab();

                Tab tab = BraveActivity.getBraveActivity().getActivityTab();
                int offsetPosition =
                        (tab != null)
                                ? ChromeSharedPreferences.getInstance()
                                        .readInt(
                                                BravePreferenceKeys
                                                                .BRAVE_RECYCLERVIEW_OFFSET_POSITION
                                                        + tab.getId(),
                                                0)
                                : 0;

                int itemPosition =
                        (tab != null)
                                ? ChromeSharedPreferences.getInstance()
                                        .readInt(
                                                BravePreferenceKeys.BRAVE_RECYCLERVIEW_POSITION
                                                        + tab.getId(),
                                                0)
                                : 0;

                if (offsetPosition == 0 && itemPosition == 0) {
                    isFeedLoaded = false;
                }

                if (!isFeedLoaded || isFromNewTab) {
                    mNtpAdapter.setNewsLoading(true);
                    getFeed(false);

                } else {
                    keepPosition();
                }
            } catch (BraveActivity.BraveActivityNotFoundException e) {
                Log.e(TAG, "setNtpRecyclerView", e);
            }
        } else {
            keepPosition();
        }

        mPrevVisibleNewsCardPosition = firstNewsFeedPosition() - 1;

        assertNonNull(mRecyclerView);
        mRecyclerView.addOnItemTouchListener(
                new OnItemTouchListener() {
                    @Override
                    public boolean onInterceptTouchEvent(
                            RecyclerView recyclerView, MotionEvent event) {
                        final View childView =
                                recyclerView.findChildViewUnder(event.getX(), event.getY());
                        if (childView == null && mSponsoredRichMediaWebView != null) {
                            mSponsoredRichMediaWebView.getView().dispatchTouchEvent(event);
                        }
                        return false;
                    }

                    @Override
                    public void onTouchEvent(RecyclerView recyclerView, MotionEvent event) {}

                    @Override
                    public void onRequestDisallowInterceptTouchEvent(boolean disallowIntercept) {}
                });

        mRecyclerView.addOnScrollListener(
                new RecyclerView.OnScrollListener() {
                    @Override
                    public void onScrollStateChanged(RecyclerView recyclerView, int newState) {
                        super.onScrollStateChanged(recyclerView, newState);

                        int firstVisibleItemPosition =
                                linearLayoutManager.findFirstVisibleItemPosition();

                        int newsFeedPosition = firstNewsFeedPosition();
                        int tabId = -1;
                        try {
                            Tab tab = BraveActivity.getBraveActivity().getActivityTab();
                            tabId = tab != null ? tab.getId() : -1;
                        } catch (BraveActivity.BraveActivityNotFoundException e) {
                            Log.e(TAG, "onScrollStateChanged", e);
                        }
                        if (newState == RecyclerView.SCROLL_STATE_IDLE) {
                            assertNonNull(mRecyclerView);
                            if (tabId != -1 && mRecyclerView.getChildCount() > 0) {
                                View firstChild = mRecyclerView.getChildAt(0);
                                if (firstChild != null) {
                                    int firstVisiblePosition =
                                            mRecyclerView.getChildAdapterPosition(firstChild);
                                    int verticalOffset = firstChild.getTop();

                                    ChromeSharedPreferences.getInstance()
                                            .writeInt(
                                                    BravePreferenceKeys
                                                                    .BRAVE_RECYCLERVIEW_OFFSET_POSITION // presubmit: ignore-long-line
                                                            + tabId,
                                                    verticalOffset);

                                    ChromeSharedPreferences.getInstance()
                                            .writeInt(
                                                    BravePreferenceKeys.BRAVE_RECYCLERVIEW_POSITION
                                                            + tabId,
                                                    firstVisiblePosition);
                                }
                            }
                        }
                        if (mIsDisplayNewsFeed
                                && firstVisibleItemPosition >= newsFeedPosition - 1) {
                            long nowMillis = System.currentTimeMillis();
                            if ((nowMillis - HOUR_MS) > mNewsFeedLastViewTime
                                    && mBraveNewsController != null) {
                                // Brave News interaction started
                                mBraveNewsController.onInteractionSessionStarted();
                            }
                            mNewsFeedLastViewTime = nowMillis;
                            if (newState == RecyclerView.SCROLL_STATE_DRAGGING) {
                                int lastVisibleItemPosition =
                                        linearLayoutManager.findLastCompletelyVisibleItemPosition();
                                if (mNewsItemsFeedCard != null
                                        && mNewsItemsFeedCard.size() > 0
                                        && lastVisibleItemPosition >= newsFeedPosition
                                        && lastVisibleItemPosition > mPrevVisibleNewsCardPosition) {
                                    short newCardViews = 0;
                                    for (int i = mPrevVisibleNewsCardPosition + 1;
                                            i <= lastVisibleItemPosition;
                                            i++) {
                                        int itemCardPosition = i - newsFeedPosition;
                                        if (itemCardPosition >= 0
                                                && itemCardPosition < mNewsItemsFeedCard.size()) {
                                            FeedItemsCard itemsCard =
                                                    mNewsItemsFeedCard.get(itemCardPosition);
                                            if (itemsCard != null) {
                                                List<FeedItemCard> feedItems =
                                                        itemsCard.getFeedItems();
                                                // Two items are shown as two cards side by side,
                                                // and three or more items is shown as one card as a
                                                // list
                                                newCardViews =
                                                        (short)
                                                                (feedItems != null
                                                                                && feedItems.size()
                                                                                        == 2
                                                                        ? 2
                                                                        : 1);
                                                mNewsSessionCardViews += newCardViews;
                                            }
                                        }
                                    }
                                    if (mBraveNewsController != null) {
                                        mBraveNewsController.onNewCardsViewed(newCardViews);
                                    }
                                    mPrevVisibleNewsCardPosition = lastVisibleItemPosition;
                                }
                            }

                            if (newState == RecyclerView.SCROLL_STATE_IDLE
                                    || newState == RecyclerView.SCROLL_STATE_DRAGGING) {
                                mFeedHash =
                                        ChromeSharedPreferences.getInstance()
                                                .readString(
                                                        BravePreferenceKeys.BRAVE_NEWS_FEED_HASH,
                                                        "");
                                // @TODO alex optimize feed availability check
                                if (mBraveNewsController != null) {
                                    mBraveNewsController.isFeedUpdateAvailable(
                                            mFeedHash,
                                            isNewsFeedAvailable -> {
                                                if (isNewsFeedAvailable) {
                                                    mPrevVisibleNewsCardPosition =
                                                            mPrevVisibleNewsCardPosition + 1;

                                                    setNewContentChanges(true);
                                                }
                                            });
                                }
                            }
                        }
                    }

                    @Override
                    public void onScrolled(RecyclerView recyclerView, int dx, int dy) {
                        assertNonNull(mNtpAdapter);
                        assertNonNull(mNewsSettingsBar);
                        assertNonNull(mNewContentLayout);

                        super.onScrolled(recyclerView, dx, dy);

                        if (mIsDisplayNewsFeed) {
                            int lastVisibleItemPosition =
                                    linearLayoutManager.findLastCompletelyVisibleItemPosition();

                            if (!mNtpAdapter.shouldDisplayNewsLoading()
                                    && mNewsItemsFeedCard != null
                                    && mNewsItemsFeedCard.size() > 0
                                    && lastVisibleItemPosition
                                            > mNtpAdapter.getStatsCount()
                                                    + mNtpAdapter.getTopSitesCount()
                                                    + mNtpAdapter.getNewContentCount()) {
                                if (mNewsSettingsBar.getVisibility() != View.VISIBLE) {
                                    mNewsSettingsBar.setVisibility(View.VISIBLE);
                                }
                                mNtpAdapter.setImageCreditAlpha(0f);
                            } else if (lastVisibleItemPosition > -1) {
                                if (mNewsSettingsBar.getVisibility() != View.GONE) {
                                    mNewsSettingsBar.setVisibility(View.GONE);
                                }
                                mNtpAdapter.setImageCreditAlpha(1f);
                            }

                            if (mNtpAdapter.isNewContent()) {
                                int firstVisibleItemPosition =
                                        linearLayoutManager.findFirstVisibleItemPosition();

                                if (firstVisibleItemPosition
                                        >= mNtpAdapter.getStatsCount()
                                                + mNtpAdapter.getTopSitesCount()) {
                                    mNewContentLayout.setVisibility(View.VISIBLE);
                                } else {
                                    mNewContentLayout.setVisibility(View.GONE);
                                }
                            } else {
                                mNewContentLayout.setVisibility(View.GONE);
                            }
                        } else if (mIsDisplayNewsOptin) {
                            int lastVisibleItemPosition =
                                    linearLayoutManager.findLastCompletelyVisibleItemPosition();

                            if (lastVisibleItemPosition == mNtpAdapter.getItemCount() - 1) {
                                mNtpAdapter.setImageCreditAlpha(0f);
                            } else {
                                mNtpAdapter.setImageCreditAlpha(1f);
                            }
                        }
                    }
                });

        mRecyclerView.addOnScrollListener(
                new RecyclerView.OnScrollListener() {
                    @Override
                    public void onScrollStateChanged(RecyclerView recyclerView, int newState) {
                        // Only treat an actual user touch-drag as "scrolled away" - programmatic
                        // jumps like keepPosition()'s scrollToPositionWithOffset() never enter
                        // the dragging state, so they correctly don't trigger this.
                        if (newState != RecyclerView.SCROLL_STATE_DRAGGING) return;
                        if (mDisclosureTooltipController != null) {
                            mDisclosureTooltipController.dismiss();
                        }
                        mTopSitesTooltipScrolledAway = true;
                        if (mTopSitesTooltip != null) {
                            mTopSitesTooltip.fadeOutAndDismiss(TOOLTIP_FADE_OUT_DURATION_MS);
                        }
                    }
                });

        maybeCreateSafeAreaReporter();
    }

    private void keepPosition() {
        try {
            Tab tab = BraveActivity.getBraveActivity().getActivityTab();
            if (tab != null) {
                int itemPosition =
                        ChromeSharedPreferences.getInstance()
                                .readInt(
                                        BravePreferenceKeys.BRAVE_RECYCLERVIEW_POSITION
                                                + tab.getId(),
                                        0);

                new Handler(Looper.getMainLooper())
                        .postDelayed(
                                () -> {
                                    assertNonNull(mRecyclerView);
                                    if (mNtpAdapter != null
                                            && mNtpAdapter.getItemCount() > itemPosition) {
                                        RecyclerView.LayoutManager manager =
                                                mRecyclerView.getLayoutManager();
                                        if (manager instanceof LinearLayoutManager) {
                                            int offsetPosition =
                                                    ChromeSharedPreferences.getInstance()
                                                            .readInt(
                                                                    BravePreferenceKeys
                                                                                    .BRAVE_RECYCLERVIEW_OFFSET_POSITION // presubmit: ignore-long-line
                                                                            + tab.getId(),
                                                                    0);

                                            if (itemPosition
                                                    == mNtpAdapter.getStatsCount()
                                                            + mNtpAdapter.getTopSitesCount()
                                                            + mNtpAdapter.getNewContentCount()) {
                                                offsetPosition -=
                                                        mNtpAdapter.getTopMarginImageCredit();
                                            }

                                            LinearLayoutManager linearLayoutManager =
                                                    (LinearLayoutManager) manager;
                                            linearLayoutManager.scrollToPositionWithOffset(
                                                    itemPosition, offsetPosition);
                                        }
                                    }
                                },
                                10);
            }
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "keepPosition", e);
        }
    }

    private int firstNewsFeedPosition() {
        if (mNtpAdapter != null) {
            return mNtpAdapter.getStatsCount() + mNtpAdapter.getTopSitesCount()
                    + mNtpAdapter.getNewContentCount() + 1;
        }
        return 0;
    }

    @Override
    public void updateNewsOptin(boolean isOptin) {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BraveNewsPreferencesV2.PREF_SHOW_OPTIN, false);
        if (isOptin) {
            BravePrefServiceBridge.getInstance().setNewsOptIn(true);
        }
        BravePrefServiceBridge.getInstance().setShowNews(isOptin);

        mIsDisplayNewsOptin = false;
        mIsDisplayNewsFeed = isOptin;
        assertNonNull(mNtpAdapter);
        mNtpAdapter.removeNewsOptin();
        mNtpAdapter.setImageCreditAlpha(1f);
        mNtpAdapter.setDisplayNewsFeed(mIsDisplayNewsFeed);

        if (isOptin && mBraveNewsController != null && BraveNewsUtils.getLocale().isEmpty()) {
            BraveNewsUtils.getBraveNewsSettingsData(mBraveNewsController, null, null);
        }
    }

    private void initPreferenceObserver() {
        mPreferenceListener =
                (prefs, key) -> {
                    if (TextUtils.equals(key, BravePreferenceKeys.BRAVE_NEWS_CHANGE_SOURCE)) {
                        if (ChromeSharedPreferences.getInstance()
                                .readBoolean(BravePreferenceKeys.BRAVE_NEWS_CHANGE_SOURCE, false)) {
                            new Handler(Looper.getMainLooper())
                                    .postDelayed(
                                            () -> {
                                                mPrevVisibleNewsCardPosition =
                                                        mPrevVisibleNewsCardPosition + 1;
                                                setNewContentChanges(true);
                                            },
                                            10);
                        }

                    } else if (TextUtils.equals(
                            key, BravePreferenceKeys.BRAVE_NEWS_PREF_SHOW_NEWS)) {
                        new Handler(Looper.getMainLooper())
                                .postDelayed(
                                        () -> {
                                            refreshFeed();
                                        },
                                        10);
                    } else if (TextUtils.equals(
                            key, BackgroundImagesPreferences.PREF_SHOW_TOP_SITES)) {
                        assertNonNull(mNtpAdapter);
                        mIsTopSitesEnabled = NtpUtil.shouldDisplayTopSites();
                        mNtpAdapter.setTopSitesEnabled(mIsTopSitesEnabled);
                        if (!mIsTopSitesEnabled) {
                            dismissTopSitesTooltip();
                        }
                    } else if (TextUtils.equals(
                            key, BackgroundImagesPreferences.PREF_SHOW_BRAVE_STATS)) {
                        assertNonNull(mNtpAdapter);
                        mIsBraveStatsEnabled = NtpUtil.shouldDisplayBraveStats();
                        mNtpAdapter.setBraveStatsEnabled(mIsBraveStatsEnabled);
                        // The stats row sits above the top-sites row, so toggling it shifts the
                        // tooltip's anchor view - dismiss since PopupWindowTooltip can't reposition
                        // itself once shown.
                        dismissTopSitesTooltip();
                    } else if (TextUtils.equals(
                            key, BravePreferenceKeys.BRAVE_NTP_RECAP_BANNER_DISMISSED)) {
                        assertNonNull(mNtpAdapter);
                        mNtpAdapter.setRecapBannerVisible(shouldDisplayRecapBanner());
                        // Shares the stats row's slot, see above.
                        dismissTopSitesTooltip();
                    }
                };
    }

    @Override
    protected void onDetachedFromWindow() {
        assertNonNull(mRecyclerView);

        if (mTopSitesTooltip != null) {
            mTopSitesTooltip.dismiss();
        }

        if (mTopSitesVisibilityListener != null) {
            mRecyclerView
                    .getViewTreeObserver()
                    .removeOnGlobalLayoutListener(mTopSitesVisibilityListener);
            mTopSitesVisibilityListener = null;
        }

        if (mTopSitesTooltipCheckListener != null) {
            mRecyclerView
                    .getViewTreeObserver()
                    .removeOnGlobalLayoutListener(mTopSitesTooltipCheckListener);
            mTopSitesTooltipCheckListener = null;
        }

        if (mDisclosureTooltipController != null) {
            mDisclosureTooltipController.dismiss();
        }
        removeTabObserver();
        removeBackgroundImagesObserver();

        if (mWorkerTask != null && mWorkerTask.getStatus() == AsyncTask.Status.RUNNING) {
            mWorkerTask.cancel(true);
            mWorkerTask = null;
        }

        var observer =
                mBgImageView != null && mBgImageViewOnGlobalLayoutListener != null
                        ? mBgImageView.getViewTreeObserver()
                        : null;
        if (observer != null && observer.isAlive()) {
            observer.removeOnGlobalLayoutListener(mBgImageViewOnGlobalLayoutListener);
            mBgImageViewOnGlobalLayoutListener = null;
        }

        if (!mIsFromBottomSheet) {
            setBackgroundResource(0);
            if (mImageDrawable != null && mImageDrawable.getBitmap() != null
                    && !mImageDrawable.getBitmap().isRecycled()) {
                mImageDrawable.getBitmap().recycle();
            }
        }

        if (mNewsItemsFeedCard != null && mNewsItemsFeedCard.size() > 0) {
            try {
                BraveActivity.getBraveActivity().setNewsItemsFeedCards(mNewsItemsFeedCard);
            } catch (BraveActivity.BraveActivityNotFoundException e) {
                Log.e(TAG, "onDetachedFromWindow", e);
            }
        }

        if (mBraveNewsController != null) {
            mBraveNewsController.close();
            mBraveNewsController = null;
        }

        maybeResetSponsoredRichMediaBackground();

        // Removes preference listener.
        ContextUtils.getAppSharedPreferences()
                .unregisterOnSharedPreferenceChangeListener(mPreferenceListener);
        mPreferenceListener = null;

        mRecyclerView.clearOnScrollListeners();
        super.onDetachedFromWindow();
    }

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);

        if (mDisclosureTooltipController != null) {
            mDisclosureTooltipController.dismiss();
        }

        if (mActivity != null && (mActivity.isFinishing() || mActivity.isDestroyed())) {
            return;
        }

        if (mSponsoredTab == null || !NTPImageUtil.shouldEnableNTPFeature()) {
            return;
        }

        // `maybeShowNTPImage()` is a no-op if configuration changes before the NTP image is ready;
        // it will be called again once NTP image is ready.
        maybeShowNTPImage();

        // The tooltip's width is fixed to the tile row's width at build() time, so it needs to
        // be rebuilt (not just repositioned) to match the tile row's new width after rotation.
        if (mTopSitesTooltip != null) {
            mTopSitesTooltip.dismiss();
        }

        new Handler(Looper.getMainLooper())
                .postDelayed(
                        () -> {
                            assertNonNull(mRecyclerView);
                            if (mNtpAdapter != null) {
                                mNtpAdapter.setRecyclerViewHeight(mRecyclerView.getHeight());
                            }
                            keepPosition();
                            maybeShowTopSitesTooltip();
                        },
                        10);
    }

    @Override
    public void loadNewContent() {
        assertNonNull(mNtpAdapter);
        assertNonNull(mNewContentText);
        assertNonNull(mNewContentProgressBar);
        assertNonNull(mNewContentLayout);

        mNtpAdapter.setNewContentLoading(true);
        mNewContentText.setVisibility(View.GONE);
        mNewContentProgressBar.setVisibility(View.VISIBLE);
        mNewContentLayout.setClickable(false);
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_NEWS_CHANGE_SOURCE, false);

        getFeed(true);
    }

    @Override
    public void getFeed(boolean isNewContent) {
        if (!isNewContent) {
            assertNonNull(mNtpAdapter);
            mNtpAdapter.setImageCreditAlpha(1f);
            mNtpAdapter.setNewsLoading(true);
        }
        Runnable onBraveNewsControllerReady =
                () -> {
                    PostTask.postTask(
                            TaskTraits.BEST_EFFORT_MAY_BLOCK,
                            () -> {
                                if (mBraveNewsController != null) {
                                    mBraveNewsController.getFeed(
                                            feed -> {
                                                runFeed(isNewContent, feed);
                                            });
                                }
                            });
                };
        initBraveNewsController(onBraveNewsControllerReady);
    }

    private void runFeed(boolean isNewContent, Feed feed) {
        if (feed == null) {
            processFeed(isNewContent);
            return;
        }

        mFeedHash = feed.hash;
        int newsItemsFeedCardSize = mNewsItemsFeedCard.size();
        new Handler(Looper.getMainLooper())
                .post(
                        () -> {
                            assertNonNull(mNtpAdapter);
                            mNtpAdapter.notifyItemRangeRemoved(
                                    mNtpAdapter.getStatsCount()
                                            + mNtpAdapter.getTopSitesCount()
                                            + 1,
                                    newsItemsFeedCardSize);
                        });

        mNewsItemsFeedCard.clear();
        ChromeSharedPreferences.getInstance()
                .writeString(BravePreferenceKeys.BRAVE_NEWS_FEED_HASH, feed.hash);

        if (feed.featuredItem != null) {
            // process Featured item
            FeedItem featuredItem = feed.featuredItem;
            FeedItemsCard featuredItemsCard = new FeedItemsCard();

            FeedItemCard featuredItemCard = new FeedItemCard();
            List<FeedItemCard> featuredCardItems = new ArrayList<>();

            featuredItemsCard.setCardType(CardType.HEADLINE);
            featuredItemsCard.setUuid(UUID.randomUUID().toString());

            featuredItemCard.setFeedItem(featuredItem);
            featuredCardItems.add(featuredItemCard);

            featuredItemsCard.setFeedItems(featuredCardItems);
            mNewsItemsFeedCard.add(featuredItemsCard);
        }

        // start page loop
        for (FeedPage page : feed.pages) {
            for (FeedPageItem cardData : page.items) {
                if (cardData.items.length == 0) {
                    continue;
                }

                FeedItemsCard feedItemsCard = new FeedItemsCard();
                feedItemsCard.setCardType(cardData.cardType);
                feedItemsCard.setUuid(UUID.randomUUID().toString());
                List<FeedItemCard> cardItems = new ArrayList<>();
                for (FeedItem item : cardData.items) {
                    FeedItemCard feedItemCard = new FeedItemCard();
                    feedItemCard.setFeedItem(item);

                    cardItems.add(feedItemCard);

                    feedItemsCard.setFeedItems(cardItems);
                }

                mNewsItemsFeedCard.add(feedItemsCard);

                // For show brave rating UI in news list at 10 th row
                if (RateUtils.getInstance().shouldShowRateDialog(mActivity)
                        && mNewsItemsFeedCard.size() == SHOW_BRAVE_RATE_ENTRY_AT) {
                    // Dummy entry for Rating prompt
                    FeedItemsCard dummy = new FeedItemsCard();
                    dummy.setCardType(CardBuilderFeedCard.CARDTYPE_BRAVE_RATING);
                    dummy.setUuid(UUID.randomUUID().toString());
                    mNewsItemsFeedCard.add(dummy);
                }
            }
        } // end page loop

        processFeed(isNewContent);
        try {
            BraveActivity.getBraveActivity().setNewsItemsFeedCards(mNewsItemsFeedCard);
            BraveActivity.getBraveActivity().setLoadedFeed(true);
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "getFeed", e);
        }
    }

    private void refreshFeed() {
        assertNonNull(mNtpAdapter);
        assertNonNull(mNewsSettingsBar);

        boolean isShowNewsOn = BravePrefServiceBridge.getInstance().getShowNews();
        mIsDisplayNewsFeed = BraveNewsUtils.shouldDisplayNewsFeed(mProfile);
        if (!isShowNewsOn) {
            mNtpAdapter.setDisplayNewsFeed(false);

            if (mNtpAdapter.isNewContent()) {
                mPrevVisibleNewsCardPosition = mPrevVisibleNewsCardPosition - 1;
                setNewContentChanges(false);
            }
            mNtpAdapter.setImageCreditAlpha(1f);
            mNewsSettingsBar.setVisibility(View.GONE);
            return;
        }

        if (mIsDisplayNewsFeed) {
            if (mIsDisplayNewsOptin) {
                mIsDisplayNewsOptin = false;
                mNtpAdapter.removeNewsOptin();
                mNtpAdapter.setImageCreditAlpha(1f);
            }
            mNtpAdapter.setDisplayNewsFeed(mIsDisplayNewsFeed);
            getFeed(false);
        }
    }

    private void processFeed(boolean isNewContent) {
        new Handler(Looper.getMainLooper())
                .post(
                        () -> {
                            assertNonNull(mNtpAdapter);
                            mNtpAdapter.setNewsLoading(false);
                            if (mNewsItemsFeedCard != null && mNewsItemsFeedCard.size() > 0) {
                                mNtpAdapter.notifyItemRangeChanged(
                                        mNtpAdapter.getStatsCount()
                                                + mNtpAdapter.getTopSitesCount(),
                                        mNtpAdapter.getItemCount()
                                                - mNtpAdapter.getStatsCount()
                                                - mNtpAdapter.getTopSitesCount());
                            }

                            if (isNewContent) {
                                mPrevVisibleNewsCardPosition = mPrevVisibleNewsCardPosition - 1;
                                setNewContentChanges(false);
                                assertNonNull(mRecyclerView);
                                RecyclerView.LayoutManager manager =
                                        mRecyclerView.getLayoutManager();
                                if (manager instanceof LinearLayoutManager) {
                                    LinearLayoutManager linearLayoutManager =
                                            (LinearLayoutManager) manager;
                                    linearLayoutManager.scrollToPositionWithOffset(
                                            mNtpAdapter.getStatsCount()
                                                    + mNtpAdapter.getTopSitesCount()
                                                    + 1,
                                            dpToPx(mActivity, 60));
                                }
                            }
                            try {
                                BraveActivity.getBraveActivity().setComesFromNewTab(false);
                            } catch (BraveActivity.BraveActivityNotFoundException e) {
                                Log.e(TAG, "processFeed", e);
                            }
                        });
    }

    private void setNewContentChanges(boolean isNewContent) {
        assertNonNull(mNewContentLayout);
        assertNonNull(mNewContentProgressBar);
        assertNonNull(mNewContentText);
        assertNonNull(mRecyclerView);

        if (isNewContent) {
            if (mNtpAdapter != null) {
                mNtpAdapter.setNewContent(true);
                RecyclerView.LayoutManager manager = mRecyclerView.getLayoutManager();
                if (manager instanceof LinearLayoutManager) {
                    LinearLayoutManager linearLayoutManager = (LinearLayoutManager) manager;
                    int firstVisibleItemPosition =
                            linearLayoutManager.findFirstVisibleItemPosition();

                    if (firstVisibleItemPosition
                            >= mNtpAdapter.getStatsCount() + mNtpAdapter.getTopSitesCount()) {
                        mNewContentLayout.setVisibility(View.VISIBLE);
                    }
                }
            }

        } else {
            if (mNtpAdapter != null) {
                mNtpAdapter.setNewContent(false);
            }
            mNewContentLayout.setVisibility(View.GONE);
            mNewContentProgressBar.setVisibility(View.GONE);
            mNewContentText.setVisibility(View.VISIBLE);
            mNewContentLayout.setClickable(true);
        }
    }

    @Initializer
    public void initialize(
            NewTabPageManager manager,
            Activity activity,
            Profile profile,
            WindowAndroid windowAndroid) {

        mProfile = profile;

        mNTPBackgroundImagesBridge = NTPBackgroundImagesBridge.getInstance(mProfile);
        mWindowAndroid = windowAndroid;
        mShouldAutoDisplayNewTabTakeoverDisclosureTooltip = !shouldShowRecentTabsSnackbar();

        assert mMvTilesContainerLayout != null : "Something has changed in the upstream!";

        if (mMvTilesContainerLayout != null && useFixedMVTLayout()) {
            ViewGroup tilesLayout = mMvTilesContainerLayout.findViewById(R.id.mv_tiles_layout);

            assert tilesLayout instanceof BraveMostVisitedTilesLayoutBase
                    : "Something has changed in the upstream!";

            if (tilesLayout instanceof BraveMostVisitedTilesLayoutBase) {
                ((BraveMostVisitedTilesLayoutBase) tilesLayout).setUseFixedLayout(true);
            }
        }

        assert (activity instanceof BraveActivity);
        mActivity = activity;
        ((BraveActivity) mActivity).dismissShieldsTooltip();
        ((BraveActivity) mActivity).setNewTabPageManager(manager);
        mFeedHash = "";
        initBraveNewsController(null);
        if (BraveNewsUtils.shouldDisplayNewsFeed(mProfile)
                && ((BraveActivity) mActivity).isLoadedFeed()) {
            CopyOnWriteArrayList<FeedItemsCard> existingNewsFeedObject =
                    ((BraveActivity) mActivity).getNewsItemsFeedCards();
            if (existingNewsFeedObject != null) {
                mNewsItemsFeedCard = existingNewsFeedObject;
            }
        }
    }

    protected boolean useFixedMVTLayout() {
        return !UserPrefs.get(assertNonNull(mProfile))
                .getBoolean(BravePref.NEW_TAB_PAGE_SHOW_BACKGROUND_IMAGE);
    }

    public void setTabProvider(Supplier<@Nullable Tab> unused_tabProvider) {}

    private void maybeShowNTPImage() {
        // Return early if the NTP image is not available yet; this method is called again once it
        // is ready.
        if (mNtpImageGlobal == null) {
            return;
        }

        Display display = mActivity.getWindowManager().getDefaultDisplay();
        Point size = new Point();
        display.getSize(size);

        if (mNtpAdapter != null) {
            mNtpAdapter.setNtpImage(mNtpImageGlobal);
        }

        boolean wasWallpaperShown = true;
        if (mNtpImageGlobal instanceof Wallpaper && ((Wallpaper) mNtpImageGlobal).isRichMedia()) {
            setupSponsoredBackgroundContent((Wallpaper) mNtpImageGlobal);
        } else {
            maybeResetSponsoredRichMediaBackground();

            if (UserPrefs.get(assertNonNull(mProfile))
                            .getBoolean(BravePref.NEW_TAB_PAGE_SHOW_BACKGROUND_IMAGE)
                    && mSponsoredTab != null
                    && NTPImageUtil.shouldEnableNTPFeature()) {
                setBackgroundImage(mNtpImageGlobal);
            } else {
                wasWallpaperShown = false;
            }
        }

        updateNewTabTakeoverDisclosure(wasWallpaperShown);
    }

    private void updateNewTabTakeoverDisclosure(boolean wasWallpaperShown) {
        boolean shouldDisplayDisclosure =
                wasWallpaperShown
                        && mNtpImageGlobal instanceof Wallpaper
                        && ((Wallpaper) mNtpImageGlobal).shouldDisplayNewTabTakeoverDisclosure();
        if (mNtpAdapter != null) {
            mNtpAdapter.setNewTabTakeoverDisclosureVisible(shouldDisplayDisclosure);
        }
        if (shouldDisplayDisclosure && mDisclosureTooltipController == null) {
            assertNonNull(mProfile);
            mDisclosureTooltipController =
                    new NewTabTakeoverDisclosureTooltipController(
                            this,
                            UserPrefs.get(mProfile),
                            BraveRewardsHelper::isRewardsEnabled,
                            NewTabTakeoverDisclosureTooltip::new,
                            this::runWhenRecyclerViewSettles,
                            mShouldAutoDisplayNewTabTakeoverDisclosureTooltip);
        } else if (!shouldDisplayDisclosure && mDisclosureTooltipController != null) {
            mDisclosureTooltipController.dismiss();
            mDisclosureTooltipController = null;
        }
    }

    private void runWhenRecyclerViewSettles(Runnable onRecyclerViewSettled) {
        RecyclerView recyclerView = mRecyclerView;
        if (recyclerView == null) {
            post(onRecyclerViewSettled);
            return;
        }

        recyclerView.post(
                () -> {
                    if (recyclerView.isShown() && !isRecyclerViewSettled(recyclerView)) {
                        recyclerView.postOnAnimation(
                                () -> runWhenRecyclerViewSettles(onRecyclerViewSettled));
                        return;
                    }
                    onRecyclerViewSettled.run();
                });
    }

    private boolean isRecyclerViewSettled(RecyclerView recyclerView) {
        return !recyclerView.isLayoutRequested()
                && recyclerView.getScrollState() == RecyclerView.SCROLL_STATE_IDLE
                && !recyclerView.isAnimating();
    }

    @Override
    public void onDisclosureLabelClicked(View disclosureLabel) {
        if (mDisclosureTooltipController == null) {
            return;
        }
        mDisclosureTooltipController.onDisclosureLabelClicked(disclosureLabel);
    }

    private void setupSponsoredBackgroundContent(Wallpaper wallpaper) {
        if (mSponsoredRichMediaWebView == null) {
            mSponsoredRichMediaWebView =
                    new SponsoredRichMediaWebView(mActivity, mWindowAndroid, mProfile);

            mBackgroundSponsoredRichMediaView = findViewById(R.id.bg_sponsored_rich_media_view);
            mBackgroundSponsoredRichMediaView.setVisibility(View.VISIBLE);
            mBackgroundSponsoredRichMediaView.addView(mSponsoredRichMediaWebView.getView());
        }

        mSponsoredRichMediaWebView.maybeLoadSponsoredRichMedia(
                wallpaper.getWallpaperId(), wallpaper.getCreativeInstanceId());

        maybeCreateSafeAreaReporter();
    }

    private void maybeResetSponsoredRichMediaBackground() {
        if (mBackgroundSponsoredRichMediaView == null || mSponsoredRichMediaWebView == null) {
            return;
        }

        destroySafeAreaReporter();

        mBackgroundSponsoredRichMediaView.setVisibility(View.GONE);
        mBackgroundSponsoredRichMediaView.removeAllViews();
        mSponsoredRichMediaWebView.destroy();
        mSponsoredRichMediaWebView = null;
    }

    private void maybeCreateSafeAreaReporter() {
        if (mRecyclerView == null
                || mNtpAdapter == null
                || mSponsoredRichMediaWebView == null
                || mBackgroundSponsoredRichMediaView == null) {
            return;
        }

        if (mSafeAreaReporter != null) {
            mSafeAreaReporter.scheduleMeasurement();
            return;
        }

        mSafeAreaReporter =
                new NewTabTakeoverSafeAreaReporter(
                        this,
                        mRecyclerView,
                        mNtpAdapter,
                        mBackgroundSponsoredRichMediaView,
                        mSponsoredRichMediaWebView);
    }

    private void destroySafeAreaReporter() {
        if (mSafeAreaReporter != null) {
            mSafeAreaReporter.destroy();
            mSafeAreaReporter = null;
        }
    }

    /**
     * Returns the height the wallpaper is cropped to, measured from the top of {@code
     * backgroundView} down to the bottom of the window.
     *
     * <p>The view is shorter than that while the window reserves room at the bottom, and it grows
     * once that room is released, for example when the url bar takes focus. A fresh crop for each
     * of those heights moves the wallpaper, so it is cropped for the tallest layout and the surplus
     * is clipped. {@link ImageView.ScaleType#MATRIX} anchors the image to the top of the view, so
     * only the bottom edge is lost.
     */
    private static int getWallpaperHeight(final View backgroundView) {
        final View rootView = backgroundView.getRootView();
        // Layout position, not draw position: the latter includes the translation the url focus
        // animation applies to this view, which would move the height again.
        final int[] position = new int[2];
        getRelativeLayoutPosition(rootView, backgroundView, position);
        return Math.max(backgroundView.getMeasuredHeight(), rootView.getHeight() - position[1]);
    }

    private void setBackgroundImage(NTPImage ntpImage) {
        mBgImageView = (ImageView) findViewById(R.id.bg_image_view);
        mBgImageView.setScaleType(ImageView.ScaleType.MATRIX);
        // The listener below is only ever created once (it's only needed to catch genuine
        // layout-size changes, e.g. rotation), so it can't close over |ntpImage| directly - a
        // later call here with a *different* image (e.g. the user picked a new one in Settings)
        // would otherwise be silently ignored. Keep it in a field the listener re-reads instead.
        mPendingBackgroundImage = ntpImage;

        int currentWidth = mBgImageView.getMeasuredWidth();
        int currentHeight = getWallpaperHeight(mBgImageView);
        if (currentWidth > 0 && currentHeight > 0) {
            // Already measured from a previous layout pass - e.g. the background changed after
            // the initial load - fetch right away instead of waiting for another layout pass
            // that may never come.
            fetchWallpaperBitmap(ntpImage, currentWidth, currentHeight);
        }

        if (mBgImageViewOnGlobalLayoutListener == null) {
            mBgImageViewOnGlobalLayoutListener =
                    new ViewTreeObserver.OnGlobalLayoutListener() {
                        private int mLastWidth;
                        private int mLastHeight;

                        @Override
                        public void onGlobalLayout() {
                            assertNonNull(mBgImageView);
                            int currentWidth = mBgImageView.getMeasuredWidth();
                            int currentHeight = getWallpaperHeight(mBgImageView);

                            // Only re-fetch if dimensions actually changed
                            if (currentWidth > 0
                                    && currentHeight > 0
                                    && (currentWidth != mLastWidth
                                            || currentHeight != mLastHeight)) {
                                mLastWidth = currentWidth;
                                mLastHeight = currentHeight;

                                if (mPendingBackgroundImage != null) {
                                    fetchWallpaperBitmap(
                                            mPendingBackgroundImage, currentWidth, currentHeight);
                                }
                            }
                        }
                    };
            mBgImageView
                    .getViewTreeObserver()
                    .addOnGlobalLayoutListener(mBgImageViewOnGlobalLayoutListener);
        }
    }

    private void fetchWallpaperBitmap(NTPImage ntpImage, int width, int height) {
        if (mWorkerTask != null) {
            mWorkerTask.cancel(true);
        }
        mWorkerTask =
                new FetchWallpaperWorkerTask(ntpImage, width, height, mWallpaperRetrievedCallback);
        mWorkerTask.executeOnExecutor(AsyncTask.THREAD_POOL_EXECUTOR);
    }

    private void getAndShowNTPImage() {
        assertNonNull(mSponsoredTab);
        // Sponsored content (New Tab Takeover ads) only makes sense when the user is seeing
        // Brave's own default backgrounds - once they've picked a custom image or solid color,
        // showing a sponsored takeover would silently override their choice.
        boolean allowSponsoredContent =
                mNTPBackgroundImagesBridge == null
                        || mNTPBackgroundImagesBridge.getSelectedBackgroundType()
                                == NTPBackgroundImagesBridge.BackgroundType.BRAVE;
        mSponsoredTab.getNTPImage(
                allowSponsoredContent,
                ntpImage -> {
                    if (mActivity == null || mActivity.isFinishing() || mActivity.isDestroyed()) {
                        return;
                    }
                    mNtpImageGlobal = ntpImage;
                    maybeShowNTPImage();
                });
    }

    private void initilizeSponsoredTab() {
        if (mNTPBackgroundImagesBridge == null) {
            return;
        }
        if (TabAttributes.from(getTab()).get(String.valueOf(getTab().getId())) == null) {
            SponsoredTab sponsoredTab =
                    new SponsoredTab(mNTPBackgroundImagesBridge, /* allowSponsoredContent= */ true);
            TabAttributes.from(getTab()).set(String.valueOf(getTab().getId()), sponsoredTab);
        }
        mSponsoredTab = TabAttributes.from(getTab()).get(String.valueOf(getTab().getId()));
    }

    private final FetchWallpaperWorkerTask.WallpaperRetrievedCallback mWallpaperRetrievedCallback =
            new FetchWallpaperWorkerTask.WallpaperRetrievedCallback() {
                @Override
                public void bgWallpaperRetrieved(Bitmap bgWallpaper) {
                    if (mBgImageView != null) {
                        mBgImageView.setImageBitmap(bgWallpaper);
                    }
                }

                @Override
                public void logoRetrieved(Wallpaper wallpaper, Bitmap logoWallpaper) {
                    mWallpaper = wallpaper;
                    mSponsoredLogo = logoWallpaper;
                    if (mNtpAdapter != null) {
                        mNtpAdapter.setSponsoredLogo(mWallpaper, logoWallpaper);
                    }
                }
            };

    private void addTabObserver() {
        removeTabObserver();
        mTabObserver =
                new TabObserver() {
                    @Override
                    public void onPageLoadStarted(Tab tab, GURL url) {
                        if (mDisclosureTooltipController != null) {
                            mDisclosureTooltipController.dismiss();
                        }
                    }
                };
        getTab().addObserver(mTabObserver);
    }

    private void removeTabObserver() {
        if (mTabObserver == null) {
            return;
        }
        getTab().removeObserver(mTabObserver);
        mTabObserver = null;
    }

    // Refreshes this NTP immediately when the user changes the background selection in
    // Settings, instead of waiting for the next tab-switcher round-trip (this view's
    // onAttachedToWindow() survives a Settings round-trip since the window itself isn't torn
    // down, so nothing else would trigger a refetch here).
    private void addBackgroundImagesObserver() {
        removeBackgroundImagesObserver();
        if (mNTPBackgroundImagesBridge == null) {
            return;
        }
        mBackgroundImagesObserver =
                new NTPBackgroundImagesBridge.NTPBackgroundImageServiceObserver() {
                    @Override
                    public void onUpdated() {
                        getAndShowNTPImage();
                    }
                };
        mNTPBackgroundImagesBridge.addObserver(mBackgroundImagesObserver);
    }

    private void removeBackgroundImagesObserver() {
        if (mBackgroundImagesObserver == null) {
            return;
        }
        if (mNTPBackgroundImagesBridge != null) {
            mNTPBackgroundImagesBridge.removeObserver(mBackgroundImagesObserver);
        }
        mBackgroundImagesObserver = null;
    }

    public void setTab(Tab tab) {
        mTab = tab;
    }

    private Tab getTab() {
        assert mTab != null;
        return mTab;
    }

    @Override
    public void onConnectionError(MojoException e) {
        if (mBraveNewsController != null) {
            mBraveNewsController.close();
        }
        mBraveNewsController = null;
        runOnUiThread(
                () -> {
                    initBraveNewsController(null);
                });
    }

    private void initBraveNewsController(final @Nullable Runnable action) {
        ThreadUtils.assertOnUiThread();
        if (mBraveNewsController != null) {
            if (action != null) {
                action.run();
            }

            return;
        }

        assertNonNull(mProfile);
        BraveNewsControllerFactory.getInstance()
                .getForProfile(mProfile, this)
                .then(
                        braveNewsController -> {
                            if (braveNewsController == null) {
                                return;
                            }
                            mBraveNewsController = braveNewsController;
                            if (mNtpAdapter != null) {
                                mNtpAdapter.setBraveNewsController(mBraveNewsController);
                            }
                            if (action != null) {
                                action.run();
                            }
                        });
    }

    /**
     * Returns whether the recent tabs snackbar should be shown, which is when variant B is active,
     * and either OPTION_NEW_TAB or OPTION_NEW_TAB_AFTER_INACTIVITY is selected. For
     * OPTION_NEW_TAB_AFTER_INACTIVITY, only when app was returned from background after inactivity
     * threshold.
     */
    private boolean shouldShowRecentTabsSnackbar() {
        if (!BraveFreshNtpHelper.isEnabled() || !BraveFreshNtpHelper.getVariant().equals("B")) {
            return false;
        }

        // Check if OPTION_NEW_TAB or OPTION_NEW_TAB_AFTER_INACTIVITY is selected
        int openingScreenOption =
                ChromeSharedPreferences.getInstance()
                        .readInt(BravePreferenceKeys.BRAVE_NEW_TAB_PAGE_OPENING_SCREEN, 1);
        if (openingScreenOption
                        != BravePreferenceKeys.BRAVE_OPENING_SCREEN_OPTION_NEW_TAB_AFTER_INACTIVITY
                && openingScreenOption != BravePreferenceKeys.BRAVE_OPENING_SCREEN_OPTION_NEW_TAB) {
            return false;
        }

        // Check the flag set by BraveReturnToChromeUtil when NTP was shown
        // For OPTION_NEW_TAB_AFTER_INACTIVITY, flag is set only after inactivity threshold
        // For OPTION_NEW_TAB, flag is set whenever NTP is shown at startup
        return ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_SHOW_RECENT_TABS_SNACKBAR, false);
    }

    private void showRecentTabsSnackbar() {
        // Clear the flag so snackbar is only shown once
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_SHOW_RECENT_TABS_SNACKBAR, false);

        // Wait for tab state to be initialized before showing snackbar.
        // On cold start, tabs are restored asynchronously, so we need to wait
        // for them to be fully loaded before searching for the last active tab.
        BraveActivity braveActivity = (BraveActivity) mActivity;
        TabModelSelector tabModelSelector = braveActivity.getTabModelSelectorSupplier().get();
        assertNonNull(tabModelSelector);
        TabModelUtils.runOnTabStateInitialized(
                tabModelSelector,
                (selector) -> {
                    BraveRecentTabsSnackbarHelper snackbarHelper =
                            new BraveRecentTabsSnackbarHelper();
                    snackbarHelper.showSnackbar(braveActivity);
                });
    }
}
