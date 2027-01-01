/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import static org.chromium.ui.base.ViewUtils.dpToPx;

import android.app.Activity;
import android.content.Context;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.Rect;
import android.text.Spannable;
import android.text.SpannableStringBuilder;
import android.text.style.UnderlineSpan;
import android.util.Pair;
import android.view.LayoutInflater;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.recyclerview.widget.RecyclerView;

import com.bumptech.glide.RequestManager;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.Log;
import org.chromium.base.task.PostTask;
import org.chromium.base.task.TaskTraits;
import org.chromium.brave_news.mojom.BraveNewsController;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.BraveConstants;
import org.chromium.chrome.browser.app.BraveActivity;
import org.chromium.chrome.browser.brave_news.CardBuilderFeedCard;
import org.chromium.chrome.browser.brave_news.models.FeedItemsCard;
import org.chromium.chrome.browser.brave_stats.BraveStatsUtil;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.ntp_background_images.NTPBackgroundImagesBridge;
import org.chromium.chrome.browser.ntp_background_images.model.BackgroundImage;
import org.chromium.chrome.browser.ntp_background_images.model.NTPImage;
import org.chromium.chrome.browser.ntp_background_images.model.SponsoredTab;
import org.chromium.chrome.browser.ntp_background_images.model.Wallpaper;
import org.chromium.chrome.browser.ntp_background_images.util.NTPImageUtil;
import org.chromium.chrome.browser.preferences.BravePref;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.settings.BackgroundImagesPreferences;
import org.chromium.chrome.browser.util.BraveTouchUtils;
import org.chromium.components.browser_ui.widget.BrowserUiListMenuUtils;
import org.chromium.components.browser_ui.widget.ListItemBuilder;
import org.chromium.components.prefs.PrefService;
import org.chromium.content_public.browser.LoadUrlParams;
import org.chromium.ui.listmenu.ListMenu;
import org.chromium.ui.listmenu.ListMenuDelegate;
import org.chromium.ui.listmenu.ListMenuHost;
import org.chromium.ui.listmenu.ListMenuItemProperties;
import org.chromium.ui.modelutil.MVCListAdapter;
import org.chromium.ui.text.SpanApplier;
import org.chromium.ui.text.SpanApplier.SpanInfo;
import org.chromium.ui.widget.RectProvider;
import org.chromium.url.Origin;

import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;

public class BraveNtpAdapter extends RecyclerView.Adapter<RecyclerView.ViewHolder> {
    private final Activity mActivity;
    private final Profile mProfile;
    private final PrefService mPrefService;
    private final NewTabPageManager mNewTabPageManager;
    private final RequestManager mGlide;
    private BraveNewsController mBraveNewsController;
    private final View mMvTilesContainerLayout;
    private final CopyOnWriteArrayList<FeedItemsCard> mNewsItems;
    private NTPImage mNtpImage;
    private final SponsoredTab mSponsoredTab;
    private Bitmap mSponsoredLogo;
    private Wallpaper mWallpaper;
    private final NTPBackgroundImagesBridge mNTPBackgroundImagesBridge;
    private final OnBraveNtpListener mOnBraveNtpListener;
    private boolean mIsDisplayNewsFeed;
    private boolean mIsDisplayNewsOptin;
    private boolean mIsNewsLoading;
    private boolean mIsNewContent;
    private boolean mIsNewContentLoading;
    private boolean mIsTopSitesEnabled;
    private boolean mIsBraveStatsEnabled;
    private boolean mIsRecapBannerVisible;
    private int mRecyclerViewHeight;
    // Screen coordinates of the last touch down, used to place the long-press menu.
    private int mLastTouchX;
    private int mLastTouchY;
    private final RecyclerView.OnItemTouchListener mTouchPointRecorder =
            new RecyclerView.SimpleOnItemTouchListener() {
                @Override
                public boolean onInterceptTouchEvent(RecyclerView rv, MotionEvent e) {
                    if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
                        mLastTouchX = (int) e.getRawX();
                        mLastTouchY = (int) e.getRawY();
                    }
                    return false;
                }
            };
    private int mStatsHeight;
    private int mTopSitesHeight;
    private int mNewContentHeight;
    private int mTopMarginImageCredit;
    private float mImageCreditAlpha = 1f;
    private boolean mIsNewTabTakeoverDisclosureVisible;

    private static final int TYPE_STATS = 1;
    private static final int TYPE_TOP_SITES = 2;
    private static final int TYPE_NEW_CONTENT = 3;
    private static final int TYPE_IMAGE_CREDIT = 4;
    private static final int TYPE_NEWS_OPTIN = 5;
    private static final int TYPE_NEWS_LOADING = 6;
    private static final int TYPE_NEWS = 7;
    private static final int TYPE_NEWS_NO_CONTENT_SOURCES = 8;
    private static final int TYPE_RECAP_BANNER = 9;

    private static final int ONE_ITEM_SPACE = 1;
    private static final int TWO_ITEMS_SPACE = 2;
    private static final String TAG = "BraveNtpAdapter";
    private static final String BRAVE_RECAP_URL = "brave://recap";

    // Matches @dimen/mvt_container_lateral_margin used on the New Tab Page layout.
    static final int CARD_MARGIN_DP = 16;

    public BraveNtpAdapter(
            Activity activity,
            Profile profile,
            PrefService prefService,
            NewTabPageManager newTabPageManager,
            OnBraveNtpListener onBraveNtpListener,
            RequestManager glide,
            CopyOnWriteArrayList<FeedItemsCard> newsItems,
            BraveNewsController braveNewsController,
            View mvTilesContainerLayout,
            NTPImage ntpImage,
            SponsoredTab sponsoredTab,
            Wallpaper wallpaper,
            Bitmap sponsoredLogo,
            NTPBackgroundImagesBridge nTPBackgroundImagesBridge,
            boolean isNewsLoading,
            int recyclerViewHeight,
            boolean isTopSitesEnabled,
            boolean isBraveStatsEnabled,
            boolean isDisplayNewsFeed,
            boolean isDisplayNewsOptin) {
        mActivity = activity;
        mProfile = profile;
        mPrefService = prefService;
        mNewTabPageManager = newTabPageManager;
        mOnBraveNtpListener = onBraveNtpListener;
        mGlide = glide;
        mNewsItems = newsItems;
        mBraveNewsController = braveNewsController;
        mMvTilesContainerLayout = mvTilesContainerLayout;
        mNtpImage = ntpImage;
        mSponsoredTab = sponsoredTab;
        mWallpaper = wallpaper;
        mSponsoredLogo = sponsoredLogo;
        mNTPBackgroundImagesBridge = nTPBackgroundImagesBridge;
        mIsNewsLoading = isNewsLoading;
        mRecyclerViewHeight = recyclerViewHeight;
        mIsTopSitesEnabled = isTopSitesEnabled;
        mIsBraveStatsEnabled = isBraveStatsEnabled;
        mIsDisplayNewsFeed = isDisplayNewsFeed;
        mIsDisplayNewsOptin = isDisplayNewsOptin;
    }

    @Override
    public void onAttachedToRecyclerView(@NonNull RecyclerView recyclerView) {
        recyclerView.addOnItemTouchListener(mTouchPointRecorder);
    }

    @Override
    public void onDetachedFromRecyclerView(@NonNull RecyclerView recyclerView) {
        recyclerView.removeOnItemTouchListener(mTouchPointRecorder);
    }

    @Override
    public void onBindViewHolder(@NonNull RecyclerView.ViewHolder holder, int position) {
        if (holder instanceof StatsViewHolder) {
            StatsViewHolder statsViewHolder = (StatsViewHolder) holder;

            statsViewHolder.mMoreOptionsImg.setOnClickListener(
                    view -> showStatsMenu(statsViewHolder.mMoreOptionsImg, null));
            List<Pair<String, String>> statsPairs = BraveStatsUtil.getStatsPairs(mProfile);

            statsViewHolder.mAdsBlockedCountTv.setText(statsPairs.get(0).first);
            statsViewHolder.mDataSavedValueTv.setText(statsPairs.get(1).first);
            statsViewHolder.mEstTimeSavedCountTv.setText(statsPairs.get(2).first);
            statsViewHolder.mAdsBlockedCountTextTv.setText(statsPairs.get(0).second);
            statsViewHolder.mDataSavedValueTextTv.setText(statsPairs.get(1).second);
            statsViewHolder.mEstTimeSavedCountTextTv.setText(statsPairs.get(2).second);

            LinearLayout.LayoutParams layoutParams =
                    new LinearLayout.LayoutParams(
                            LinearLayout.LayoutParams.MATCH_PARENT,
                            LinearLayout.LayoutParams.WRAP_CONTENT);
            int margin = dpToPx(mActivity, CARD_MARGIN_DP);
            layoutParams.setMargins(margin, margin, margin, 0);
            statsViewHolder.mNtpStatsLayout.setLayoutParams(layoutParams);
            statsViewHolder.mNtpStatsLayout.setOnLongClickListener(
                    view -> {
                        showStatsMenu(
                                statsViewHolder.mMoreOptionsImg,
                                new Rect(mLastTouchX, mLastTouchY, mLastTouchX, mLastTouchY));
                        return true;
                    });

            mStatsHeight = NTPImageUtil.getViewHeight(statsViewHolder.itemView) + margin;

        } else if (holder instanceof RecapBannerViewHolder) {
            RecapBannerViewHolder recapBannerViewHolder = (RecapBannerViewHolder) holder;

            recapBannerViewHolder.mText.setText(
                    SpanApplier.applySpans(
                            mActivity.getString(R.string.ntp_recap_banner_text),
                            new SpanInfo("<link>", "</link>", new UnderlineSpan())));
            recapBannerViewHolder.mCloseImg.setOnClickListener(
                    view -> {
                        ChromeSharedPreferences.getInstance()
                                .writeBoolean(
                                        BravePreferenceKeys.BRAVE_NTP_RECAP_BANNER_DISMISSED, true);
                    });

            LinearLayout.LayoutParams layoutParams =
                    new LinearLayout.LayoutParams(
                            LinearLayout.LayoutParams.MATCH_PARENT,
                            LinearLayout.LayoutParams.WRAP_CONTENT);
            int margin = dpToPx(mActivity, CARD_MARGIN_DP);
            layoutParams.setMargins(margin, margin, margin, 0);
            recapBannerViewHolder.mBannerLayout.setLayoutParams(layoutParams);
            recapBannerViewHolder.mBannerLayout.setOnClickListener(
                    view -> {
                        mNewTabPageManager.loadUrl(
                                new LoadUrlParams(BRAVE_RECAP_URL), /* incognito= */ false);
                    });

            mStatsHeight = NTPImageUtil.getViewHeight(recapBannerViewHolder.itemView) + margin;

        } else if (holder instanceof TopSitesViewHolder) {
            if (!mIsTopSitesEnabled) {
                mMvTilesContainerLayout.setVisibility(View.GONE);
                mMvTilesContainerLayout.setLayoutParams(
                        new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0));
                mTopSitesHeight = 0;
            } else {
                LinearLayout.LayoutParams layoutParams =
                        new LinearLayout.LayoutParams(
                                LinearLayout.LayoutParams.MATCH_PARENT,
                                LinearLayout.LayoutParams.WRAP_CONTENT);
                int margin = dpToPx(mActivity, CARD_MARGIN_DP);
                layoutParams.setMargins(margin, margin, margin, 0);

                mMvTilesContainerLayout.setVisibility(View.VISIBLE);
                mMvTilesContainerLayout.setLayoutParams(layoutParams);
                mMvTilesContainerLayout.setBackgroundResource(R.drawable.rounded_dark_bg_alpha);
                mTopSitesHeight = NTPImageUtil.getViewHeight(holder.itemView) + margin;
            }

        } else if (holder instanceof NewContentViewHolder) {
            NewContentViewHolder newContentViewHolder = (NewContentViewHolder) holder;

            newContentViewHolder.mNewContentLayout.setOnClickListener(
                    view -> {
                        mOnBraveNtpListener.loadNewContent();
                    });

            if (mIsNewContentLoading) {
                newContentViewHolder.mNewContentLayout.setClickable(false);
                newContentViewHolder.mNewContentText.setVisibility(View.GONE);
                newContentViewHolder.mNewContentProgressBar.setVisibility(View.VISIBLE);
            } else {
                newContentViewHolder.mNewContentLayout.setClickable(true);
                newContentViewHolder.mNewContentText.setVisibility(View.VISIBLE);
                newContentViewHolder.mNewContentProgressBar.setVisibility(View.GONE);
            }
            mNewContentHeight =
                    NTPImageUtil.getViewHeight(newContentViewHolder.itemView)
                            + dpToPx(mActivity, 10);

        } else if (holder instanceof ImageCreditViewHolder) {
            ImageCreditViewHolder imageCreditViewHolder = (ImageCreditViewHolder) holder;

            if (mPrefService.getBoolean(BravePref.NEW_TAB_PAGE_SHOW_BACKGROUND_IMAGE)
                    && mSponsoredTab != null
                    && NTPImageUtil.shouldEnableNTPFeature()) {
                if (mNtpImage instanceof BackgroundImage) {
                    BackgroundImage backgroundImage = (BackgroundImage) mNtpImage;
                    imageCreditViewHolder.mSponsoredLogo.setVisibility(View.GONE);

                    if (backgroundImage.getImageCredit() != null) {
                        String imageCreditStr =
                                String.format(
                                        mActivity
                                                .getResources()
                                                .getString(
                                                        R.string.photo_by,
                                                        backgroundImage
                                                                .getImageCredit()
                                                                .getName()));

                        SpannableStringBuilder spannableString =
                                new SpannableStringBuilder(imageCreditStr);
                        spannableString.setSpan(
                                new android.text.style.StyleSpan(android.graphics.Typeface.BOLD),
                                ((imageCreditStr.length() - 1)
                                        - (backgroundImage.getImageCredit().getName().length()
                                                - 1)),
                                imageCreditStr.length(),
                                Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);

                        imageCreditViewHolder.mCreditTv.setText(spannableString);
                        imageCreditViewHolder.mCreditTv.setVisibility(View.VISIBLE);

                        imageCreditViewHolder.mCreditTv.setOnClickListener(
                                view -> {
                                    if (backgroundImage.getImageCredit() != null) {
                                        mNewTabPageManager.loadUrl(
                                                new LoadUrlParams(
                                                        backgroundImage.getImageCredit().getUrl()),
                                                /* incognito= */ false);
                                    }
                                });
                    }
                }
            }
            if (mSponsoredLogo != null) {
                imageCreditViewHolder.mSponsoredLogo.setVisibility(View.VISIBLE);
                imageCreditViewHolder.mSponsoredLogo.setImageBitmap(mSponsoredLogo);
                imageCreditViewHolder.mSponsoredLogo.setOnClickListener(
                        view -> {
                            if (mWallpaper.getLogoDestinationUrl() != null) {
                                if (mActivity instanceof BraveActivity) {
                                    // Do a renderer initiated navigation to open links
                                    // in their app/PWA (if installed).
                                    LoadUrlParams loadUrlParams =
                                            new LoadUrlParams(mWallpaper.getLogoDestinationUrl());
                                    loadUrlParams.setIsRendererInitiated(true);
                                    loadUrlParams.setHasUserGesture(true);
                                    loadUrlParams.setInitiatorOrigin(Origin.createOpaqueOrigin());
                                    ((BraveActivity) mActivity)
                                            .getActivityTab()
                                            .loadUrl(loadUrlParams);
                                }
                                mNTPBackgroundImagesBridge.wallpaperLogoClicked(mWallpaper);
                            }
                        });
                imageCreditViewHolder.mSponsoredLogoBottomSpace.setVisibility(
                        mIsNewTabTakeoverDisclosureVisible ? View.GONE : View.VISIBLE);
            }

            boolean isImageCreditPositioned = mRecyclerViewHeight > 0;
            TextView disclosureLabel = imageCreditViewHolder.mDisclosureLabel;
            if (mIsNewTabTakeoverDisclosureVisible && isImageCreditPositioned) {
                disclosureLabel.setVisibility(View.VISIBLE);
                disclosureLabel.setAlpha(mImageCreditAlpha);
                disclosureLabel.setEnabled(mImageCreditAlpha > 0f);
                disclosureLabel.setOnClickListener(
                        view -> mOnBraveNtpListener.onDisclosureLabelClicked(view));
                disclosureLabel.setOnLongClickListener(
                        view -> {
                            mOnBraveNtpListener.onDisclosureLabelClicked(view);
                            return true;
                        });
            } else {
                disclosureLabel.setVisibility(View.GONE);
                disclosureLabel.setOnClickListener(null);
                disclosureLabel.setOnLongClickListener(null);
            }

            if (isImageCreditPositioned) {
                LinearLayout.LayoutParams layoutParams =
                        new LinearLayout.LayoutParams(
                                LinearLayout.LayoutParams.MATCH_PARENT,
                                LinearLayout.LayoutParams.WRAP_CONTENT);

                int extraMarginForNews =
                        (mIsDisplayNewsOptin || shouldDisplayNewsLoading() || mIsDisplayNewsFeed)
                                ? dpToPx(mActivity, 30)
                                : 0;

                mTopMarginImageCredit =
                        mRecyclerViewHeight
                                - NTPImageUtil.getViewHeight(imageCreditViewHolder.itemView)
                                - extraMarginForNews;

                if (getStatsCount() == 1) {
                    mTopMarginImageCredit -= mStatsHeight;
                } else {
                    mTopMarginImageCredit -= dpToPx(mActivity, CARD_MARGIN_DP);
                }

                if (mIsTopSitesEnabled) {
                    mTopMarginImageCredit -= mTopSitesHeight;
                }

                if (mIsNewContent) {
                    mTopMarginImageCredit -= mNewContentHeight;
                }

                if (mTopMarginImageCredit < 0) {
                    mTopMarginImageCredit = 0;
                }

                layoutParams.setMargins(0, mTopMarginImageCredit, 0, 0);

                imageCreditViewHolder.mNtpImageCreditLayout.setLayoutParams(layoutParams);
            }
            imageCreditViewHolder.mImageCreditLayout.setAlpha(mImageCreditAlpha);

        } else if (holder instanceof NewsOptinViewHolder) {
            NewsOptinViewHolder newsOptinViewHolder = (NewsOptinViewHolder) holder;

            LinearLayout.LayoutParams layoutParams = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            int margin = dpToPx(mActivity, 30);
            layoutParams.setMargins(margin, 0, margin, margin);

            newsOptinViewHolder.itemView.setLayoutParams(layoutParams);

            newsOptinViewHolder.mOptinClose.setOnClickListener(
                    view -> {
                        mOnBraveNtpListener.updateNewsOptin(false);
                    });

            newsOptinViewHolder.mOptinLearnMore.setOnClickListener(
                    view -> {
                        mNewTabPageManager.loadUrl(
                                new LoadUrlParams(BraveConstants.BRAVE_NEWS_LEARN_MORE_URL),
                                /* incognito= */ false);
                    });

            newsOptinViewHolder.mOptinButton.setOnClickListener(
                    view -> {
                        mOnBraveNtpListener.updateNewsOptin(true);
                        mOnBraveNtpListener.getFeed(false);
                    });

        } else if (holder instanceof NewsViewHolder) {
            NewsViewHolder newsViewHolder = (NewsViewHolder) holder;
            newsViewHolder.mLinearLayout.removeAllViews();

            int newsLoadingCount = shouldDisplayNewsLoading() ? 1 : 0;
            int newsPosition =
                    position
                            - getStatsCount()
                            - getTopSitesCount()
                            - ONE_ITEM_SPACE
                            - getNewContentCount()
                            - newsLoadingCount;
            if (newsPosition < mNewsItems.size() && newsPosition >= 0) {
                FeedItemsCard newsItem = mNewsItems.get(newsPosition);
                if (mBraveNewsController != null) {
                    new CardBuilderFeedCard(
                            mBraveNewsController,
                            mGlide,
                            newsViewHolder.mLinearLayout,
                            mActivity,
                            newsPosition,
                            newsItem,
                            newsItem.getCardType());
                }
            }
        } else if (holder instanceof NoSourcesViewHolder) {
            NoSourcesViewHolder noSourcesViewHolder = (NoSourcesViewHolder) holder;

            LinearLayout.LayoutParams layoutParams = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            int margin = dpToPx(mActivity, 30);
            layoutParams.setMargins(margin, 0, margin, margin);

            noSourcesViewHolder.itemView.setLayoutParams(layoutParams);

            noSourcesViewHolder.mBtnChooseContent.setOnClickListener(
                    view -> {
                        if (mActivity instanceof BraveActivity) {
                            ((BraveActivity) mActivity).openBraveNewsSettings();
                        }
                    });
        }
    }

    @Override
    public int getItemCount() {
        int statsCount = getStatsCount();
        int topSitesCount = getTopSitesCount();
        int newsLoadingCount = shouldDisplayNewsLoading() ? 1 : 0;
        if (mIsDisplayNewsOptin) {
            return statsCount + topSitesCount + TWO_ITEMS_SPACE + newsLoadingCount;
        } else if (mIsDisplayNewsFeed) {
            int newsCount = 0;
            if (mNewsItems.size() > 0) {
                newsCount = mNewsItems.size();
            } else if (newsLoadingCount == 0) {
                newsCount = 1;
            }
            return statsCount + topSitesCount + ONE_ITEM_SPACE + getNewContentCount()
                    + newsLoadingCount + newsCount;
        } else {
            return statsCount + topSitesCount + ONE_ITEM_SPACE + newsLoadingCount;
        }
    }

    @NonNull
    @Override
    public RecyclerView.ViewHolder onCreateViewHolder(ViewGroup parent, int viewType) {
        View view;

        switch (viewType) {
            case TYPE_STATS:
                view =
                        LayoutInflater.from(parent.getContext())
                                .inflate(R.layout.brave_stats_layout, parent, false);
                return new StatsViewHolder(view);
            case TYPE_RECAP_BANNER:
                view =
                        LayoutInflater.from(parent.getContext())
                                .inflate(R.layout.brave_recap_banner_layout, parent, false);
                return new RecapBannerViewHolder(view);
            case TYPE_TOP_SITES:
                {
                    // mMvTilesContainerLayout may have been placed in the NTP layout tree by
                    // initializeSiteSectionView (via ViewStub inflation). Detach it first so
                    // RecyclerView can adopt it as an item view without an "already has a parent"
                    // error.
                    ViewGroup existingParent = (ViewGroup) mMvTilesContainerLayout.getParent();
                    if (existingParent != null) existingParent.removeView(mMvTilesContainerLayout);
                    return new TopSitesViewHolder(mMvTilesContainerLayout);
                }
            case TYPE_NEW_CONTENT:
                view =
                        LayoutInflater.from(parent.getContext())
                                .inflate(R.layout.brave_news_load_new_content, parent, false);
                return new NewContentViewHolder(view);
            case TYPE_IMAGE_CREDIT:
                view =
                        LayoutInflater.from(parent.getContext())
                                .inflate(R.layout.ntp_image_credit, parent, false);
                return new ImageCreditViewHolder(view);
            case TYPE_NEWS_OPTIN:
                view =
                        LayoutInflater.from(parent.getContext())
                                .inflate(R.layout.optin_layout, parent, false);
                return new NewsOptinViewHolder(view);
            case TYPE_NEWS_LOADING:
                view =
                        LayoutInflater.from(parent.getContext())
                                .inflate(R.layout.news_loading, parent, false);
                return new NewsLoadingViewHolder(view);
            case TYPE_NEWS_NO_CONTENT_SOURCES:
                view =
                        LayoutInflater.from(parent.getContext())
                                .inflate(R.layout.brave_news_no_sources, parent, false);
                return new NoSourcesViewHolder(view);
            default:
                view =
                        LayoutInflater.from(parent.getContext())
                                .inflate(R.layout.brave_news_row, parent, false);
                return new NewsViewHolder(view);
        }
    }

    @Override
    public int getItemViewType(int position) {
        int statsCount = getStatsCount();
        int topSitesCount = getTopSitesCount();

        if (position == 0 && statsCount == 1) {
            return mIsRecapBannerVisible ? TYPE_RECAP_BANNER : TYPE_STATS;
        } else if (topSitesCount == 1 && position == statsCount) {
            return TYPE_TOP_SITES;
        } else if (position == statsCount + topSitesCount && mIsNewContent) {
            return TYPE_NEW_CONTENT;
        } else if ((position == statsCount + topSitesCount && !mIsNewContent)
                || (position == statsCount + topSitesCount + ONE_ITEM_SPACE && mIsNewContent)) {
            return TYPE_IMAGE_CREDIT;
        } else if (position == statsCount + topSitesCount + ONE_ITEM_SPACE
                && mIsDisplayNewsOptin
                && !mIsNewContent) {
            return TYPE_NEWS_OPTIN;
        } else if (position == statsCount + topSitesCount + ONE_ITEM_SPACE
                && shouldDisplayNewsLoading()
                && !mIsNewContent) {
            return TYPE_NEWS_LOADING;
        } else if (!shouldDisplayNewsLoading() && mNewsItems.size() == 0) {
            return TYPE_NEWS_NO_CONTENT_SOURCES;
        } else {
            return TYPE_NEWS;
        }
    }

    // The recap banner temporarily takes the stats widget's slot, even if stats are hidden.
    public int getStatsCount() {
        return mIsBraveStatsEnabled || mIsRecapBannerVisible ? 1 : 0;
    }

    public int getTopSitesCount() {
        // The Top Sites row wraps a reused singleton view (mMvTilesContainerLayout), not a
        // fresh view RecyclerView creates/destroys. Removing/re-inserting it (notifyItemRemoved
        // + notifyItemInserted) corrupts RecyclerView's predictive-layout bookkeeping if both
        // ops land in the same deferred layout pass. Keep it a permanent slot; toggling only
        // changes its bound content/visibility, never its presence in the adapter.
        return 1;
    }

    public int getTopItemsCount() {
        return getStatsCount() + getTopSitesCount() + getNewContentCount();
    }

    public void setTopSitesEnabled(boolean isTopSitesEnabled) {
        if (mIsTopSitesEnabled != isTopSitesEnabled) {
            mIsTopSitesEnabled = isTopSitesEnabled;
            // The row's position never changes (see getTopSitesCount()), so a rebind is all
            // that's needed - no insert/remove, and nothing after it shifts.
            notifyItemChanged(getStatsCount());
        }
    }

    public void setBraveStatsEnabled(boolean isBraveStatsEnabled) {
        if (mIsBraveStatsEnabled != isBraveStatsEnabled) {
            int oldStatsCount = getStatsCount();
            mIsBraveStatsEnabled = isBraveStatsEnabled;
            onStatsSlotChanged(oldStatsCount);
        }
    }

    public void setRecapBannerVisible(boolean isRecapBannerVisible) {
        if (mIsRecapBannerVisible != isRecapBannerVisible) {
            int oldStatsCount = getStatsCount();
            mIsRecapBannerVisible = isRecapBannerVisible;
            onStatsSlotChanged(oldStatsCount);
        }
    }

    private void onStatsSlotChanged(int oldStatsCount) {
        int statsCount = getStatsCount();
        if (statsCount == oldStatsCount) {
            // The slot stays, but may swap between the recap banner and the stats widget.
            if (statsCount == 1) notifyItemChanged(0);
            return;
        }
        if (statsCount == 1) {
            notifyItemInserted(0);
        } else {
            notifyItemRemoved(0);
        }
        // Rebind items shifted by the insert/remove above so they're positioned correctly.
        notifyItemRangeChanged(
                statsCount,
                statsCount + getTopSitesCount() + getNewContentCount() + ONE_ITEM_SPACE);
    }

    public void setDisplayNewsFeed(boolean isDisplayNewsFeed) {
        if (mIsDisplayNewsFeed != isDisplayNewsFeed) {
            mIsDisplayNewsFeed = isDisplayNewsFeed;
            if (mIsDisplayNewsFeed) {
                notifyItemRangeChanged(getStatsCount() + getTopSitesCount(), TWO_ITEMS_SPACE);
            } else {
                notifyItemRangeRemoved(
                        getStatsCount() + getTopSitesCount() + ONE_ITEM_SPACE, mNewsItems.size());
                notifyItemChanged(getStatsCount() + getTopSitesCount());
            }
        }
    }

    public void removeNewsOptin() {
        mIsDisplayNewsOptin = false;
        notifyItemRemoved(getStatsCount() + getTopSitesCount() + ONE_ITEM_SPACE);
    }

    public boolean shouldDisplayNewsLoading() {
        return mIsNewsLoading && mIsDisplayNewsFeed;
    }

    public int getTopMarginImageCredit() {
        return mTopMarginImageCredit;
    }

    public void setNewsLoading(boolean isNewsLoading) {
        mIsNewsLoading = isNewsLoading;
        if (isNewsLoading) {
            notifyItemInserted(getStatsCount() + getTopSitesCount() + ONE_ITEM_SPACE);
        } else {
            notifyItemRemoved(getStatsCount() + getTopSitesCount() + ONE_ITEM_SPACE);
        }
        notifyItemRangeChanged(getStatsCount() + getTopSitesCount(), TWO_ITEMS_SPACE);
    }

    public void setNewContent(boolean isNewContent) {
        if (mIsNewContent != isNewContent) {
            mIsNewContent = isNewContent;
            int newContentPosition = getStatsCount() + getTopSitesCount();
            if (!isNewContent) {
                mIsNewContentLoading = false;
                notifyItemRemoved(newContentPosition);
            } else {
                notifyItemInserted(newContentPosition);
            }

            notifyItemRangeChanged(newContentPosition, TWO_ITEMS_SPACE);
        }
    }

    public boolean isNewContent() {
        return mIsNewContent;
    }

    public void setNewContentLoading(boolean isNewContentLoading) {
        mIsNewContentLoading = isNewContentLoading;
        notifyItemChanged(getStatsCount() + getTopSitesCount());
    }

    public int getNewContentCount() {
        return mIsNewContent ? 1 : 0;
    }

    public void setSponsoredLogo(Wallpaper wallpaper, Bitmap sponsoredLogo) {
        mWallpaper = wallpaper;
        mSponsoredLogo = sponsoredLogo;
        notifyItemChanged(getStatsCount() + getTopSitesCount() + getNewContentCount());
    }

    public void setNtpImage(NTPImage ntpImage) {
        mNtpImage = ntpImage;
        notifyItemChanged(getStatsCount() + getTopSitesCount() + getNewContentCount());
    }

    public void setNewTabTakeoverDisclosureVisible(boolean isVisible) {
        if (mIsNewTabTakeoverDisclosureVisible == isVisible) {
            return;
        }
        mIsNewTabTakeoverDisclosureVisible = isVisible;
        notifyItemChanged(getStatsCount() + getTopSitesCount() + getNewContentCount());
    }

    public void setBraveNewsController(BraveNewsController braveNewsController) {
        mBraveNewsController = braveNewsController;
        notifyItemChanged(
                getStatsCount() + getTopSitesCount() + getNewContentCount() + ONE_ITEM_SPACE);
    }

    public void setImageCreditAlpha(float alpha) {
        if (mImageCreditAlpha == alpha) {
            return;
        }
        // We have to use PostTask otherwise it's possible to get IllegalStateException
        // during a call to notifyItemChanged when scrolling is in progress, see details
        // here https://github.com/brave/brave-browser/issues/29343
        PostTask.postTask(
                TaskTraits.UI_DEFAULT,
                () -> {
                    mImageCreditAlpha = alpha;
                    try {
                        notifyItemChanged(
                                getStatsCount() + getTopSitesCount() + getNewContentCount());
                    } catch (IllegalStateException e) {
                        Log.e(TAG, "setImageCreditAlpha", e);
                    }
                });
    }

    public void setRecyclerViewHeight(int recyclerViewHeight) {
        mRecyclerViewHeight = recyclerViewHeight;
        int count = getStatsCount() + getTopSitesCount() + getNewContentCount() + ONE_ITEM_SPACE;
        if (getItemCount() > count) {
            count += 1;
        }
        notifyItemRangeChanged(0, count);
    }

    /**
     * @param anchorRect Where to show the menu, in screen coordinates, or null to anchor it to
     *     {@code anchor}.
     */
    private void showStatsMenu(View anchor, @Nullable Rect anchorRect) {
        MVCListAdapter.ModelList menuModel = new MVCListAdapter.ModelList();
        menuModel.add(
                new ListItemBuilder()
                        .withTitleRes(R.string.ntp_stats_menu_privacy_report)
                        .withMenuId(R.id.ntp_stats_menu_privacy_report)
                        .withStartIconRes(R.drawable.ic_shield_done)
                        .build());
        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_RECAP)) {
            menuModel.add(
                    new ListItemBuilder()
                            .withTitleRes(R.string.ntp_stats_menu_launch_recap)
                            .withMenuId(R.id.ntp_stats_menu_launch_recap)
                            .withStartIconRes(R.drawable.ic_history)
                            .build());
        }
        menuModel.add(
                new ListItemBuilder()
                        .withTitleRes(R.string.ntp_stats_menu_hide)
                        .withMenuId(R.id.ntp_stats_menu_hide)
                        .withStartIconRes(R.drawable.ic_eye_off)
                        .build());

        ListMenu menu =
                BrowserUiListMenuUtils.getBasicListMenu(
                        anchor.getContext(),
                        menuModel,
                        (model, view) -> {
                            int id = model.get(ListMenuItemProperties.MENU_ITEM_ID);
                            if (id == R.id.ntp_stats_menu_privacy_report) {
                                mOnBraveNtpListener.checkForBraveStats();
                            } else if (id == R.id.ntp_stats_menu_launch_recap) {
                                mNewTabPageManager.loadUrl(
                                        new LoadUrlParams(BRAVE_RECAP_URL), /* incognito= */ false);
                            } else if (id == R.id.ntp_stats_menu_hide) {
                                ChromeSharedPreferences.getInstance()
                                        .writeBoolean(
                                                BackgroundImagesPreferences.PREF_SHOW_BRAVE_STATS,
                                                false);
                            }
                        });
        ListMenuHost menuHost = new ListMenuHost(anchor, null);
        menuHost.setMenuMaxWidth(anchor.getResources().getDimensionPixelSize(R.dimen.menu_width));
        menuHost.tryToFitLargestItem(true);
        menuHost.setDelegate(
                new ListMenuDelegate() {
                    @Override
                    public ListMenu getListMenu() {
                        return menu;
                    }

                    @Override
                    public RectProvider getRectProvider(View view) {
                        return anchorRect != null
                                ? new RectProvider(anchorRect)
                                : ListMenuDelegate.super.getRectProvider(view);
                    }
                },
                /* overrideOnClickListener= */ false);
        menuHost.showMenu();
    }

    public static class StatsViewHolder extends RecyclerView.ViewHolder {
        LinearLayout mNtpStatsLayout;
        LinearLayout mTitleLayout;
        ImageView mMoreOptionsImg;
        TextView mAdsBlockedCountTv;
        TextView mAdsBlockedCountTextTv;
        TextView mDataSavedValueTv;
        TextView mDataSavedValueTextTv;
        TextView mEstTimeSavedCountTv;
        TextView mEstTimeSavedCountTextTv;

        StatsViewHolder(View itemView) {
            super(itemView);
            this.mNtpStatsLayout = (LinearLayout) itemView.findViewById(R.id.ntp_stats_layout);
            this.mTitleLayout = (LinearLayout) itemView.findViewById(R.id.brave_stats_title_layout);
            this.mMoreOptionsImg = (ImageView) itemView.findViewById(R.id.widget_more_option);
            this.mAdsBlockedCountTv =
                    (TextView) itemView.findViewById(R.id.brave_stats_text_ads_count);
            this.mAdsBlockedCountTextTv =
                    (TextView) itemView.findViewById(R.id.brave_stats_text_ads_count_text);
            this.mDataSavedValueTv =
                    (TextView) itemView.findViewById(R.id.brave_stats_data_saved_value);
            this.mDataSavedValueTextTv =
                    (TextView) itemView.findViewById(R.id.brave_stats_data_saved_value_text);
            this.mEstTimeSavedCountTv =
                    (TextView) itemView.findViewById(R.id.brave_stats_text_time_count);
            this.mEstTimeSavedCountTextTv =
                    (TextView) itemView.findViewById(R.id.brave_stats_text_time_count_text);
            BraveTouchUtils.ensureMinTouchTarget(this.mMoreOptionsImg);
        }
    }

    public static class RecapBannerViewHolder extends RecyclerView.ViewHolder {
        LinearLayout mBannerLayout;
        TextView mText;
        ImageView mCloseImg;

        RecapBannerViewHolder(View itemView) {
            super(itemView);
            this.mBannerLayout = itemView.findViewById(R.id.ntp_recap_banner_layout);
            this.mText = itemView.findViewById(R.id.recap_banner_text);
            this.mCloseImg = itemView.findViewById(R.id.recap_banner_close);
        }
    }

    public static class TopSitesViewHolder extends RecyclerView.ViewHolder {
        TopSitesViewHolder(View itemView) {
            super(itemView);
        }
    }

    public static class NewContentViewHolder extends RecyclerView.ViewHolder {
        LinearLayout mNewContentLayout;
        TextView mNewContentText;
        ProgressBar mNewContentProgressBar;

        NewContentViewHolder(View itemView) {
            super(itemView);
            this.mNewContentLayout = (LinearLayout) itemView.findViewById(R.id.new_content_layout);
            this.mNewContentProgressBar =
                    (ProgressBar) itemView.findViewById(R.id.new_content_loading_spinner);
            this.mNewContentText = (TextView) itemView.findViewById(R.id.new_content_button_text);
        }
    }

    public static class ImageCreditViewHolder extends RecyclerView.ViewHolder {
        LinearLayout mNtpImageCreditLayout;
        FrameLayout mImageCreditLayout;
        TextView mCreditTv;
        ImageView mSponsoredLogo;
        View mSponsoredLogoBottomSpace;
        TextView mDisclosureLabel;

        ImageCreditViewHolder(View itemView) {
            super(itemView);
            this.mNtpImageCreditLayout =
                    (LinearLayout) itemView.findViewById(R.id.ntp_image_credit_layout);
            this.mImageCreditLayout = (FrameLayout) itemView.findViewById(R.id.image_credit_layout);
            this.mCreditTv = (TextView) itemView.findViewById(R.id.credit_text);
            this.mSponsoredLogo = (ImageView) itemView.findViewById(R.id.sponsored_logo);
            this.mSponsoredLogoBottomSpace =
                    itemView.findViewById(R.id.sponsored_logo_bottom_space);
            this.mDisclosureLabel = (TextView) itemView.findViewById(R.id.sponsored_label);
            BraveTouchUtils.ensureMinTouchTarget(this.mCreditTv);
            BraveTouchUtils.ensureMinTouchTarget(this.mDisclosureLabel);
            Context context = itemView.getContext();
            Resources resources = context.getResources();
            this.mDisclosureLabel.setShadowLayer(
                    resources.getDimension(R.dimen.new_tab_takeover_disclosure_label_shadow_radius),
                    /* dx= */ 0,
                    resources.getDimension(R.dimen.new_tab_takeover_disclosure_label_shadow_dy),
                    context.getColor(R.color.black_alpha_30));
        }
    }

    public static class NewsOptinViewHolder extends RecyclerView.ViewHolder {
        FrameLayout mOptinButton;
        ProgressBar mOptinLoadingSpinner;
        ImageView mOptinClose;
        TextView mOptinLearnMore;
        TextView mOptinTv;

        NewsOptinViewHolder(View itemView) {
            super(itemView);
            mOptinButton = (FrameLayout) itemView.findViewById(R.id.optin_button);
            mOptinClose = (ImageView) itemView.findViewById(R.id.close_optin);
            mOptinLearnMore = (TextView) itemView.findViewById(R.id.optin_learnmore);
            mOptinTv = (TextView) itemView.findViewById(R.id.optin_button_text);
            mOptinLoadingSpinner = (ProgressBar) itemView.findViewById(R.id.optin_loading_spinner);
            BraveTouchUtils.ensureMinTouchTarget(mOptinButton);
            BraveTouchUtils.ensureMinTouchTarget(mOptinLearnMore);
        }
    }

    public static class NewsLoadingViewHolder extends RecyclerView.ViewHolder {
        LinearLayout mLinearLayout;

        NewsLoadingViewHolder(View itemView) {
            super(itemView);
            this.mLinearLayout = (LinearLayout) itemView.findViewById(R.id.card_layout);
        }
    }

    public static class NewsViewHolder extends RecyclerView.ViewHolder {
        LinearLayout mLinearLayout;

        NewsViewHolder(View itemView) {
            super(itemView);
            this.mLinearLayout = (LinearLayout) itemView.findViewById(R.id.card_layout);
        }
    }

    public static class NoSourcesViewHolder extends RecyclerView.ViewHolder {
        Button mBtnChooseContent;

        NoSourcesViewHolder(View itemView) {
            super(itemView);
            this.mBtnChooseContent = (Button) itemView.findViewById(R.id.btn_choose_content);
        }
    }
}
