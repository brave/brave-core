/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download.settings;

import static org.chromium.build.NullUtil.assumeNonNull;

import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;

import androidx.annotation.VisibleForTesting;
import androidx.preference.Preference;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.Callback;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.BraveFeatureUtil;
import org.chromium.chrome.browser.BraveRelaunchUtils;
import org.chromium.chrome.browser.download.BraveDownloadDeleteSelection;
import org.chromium.chrome.browser.download.BraveDownloadHiddenStore;
import org.chromium.chrome.browser.download.BraveUndoSnackbar;
import org.chromium.chrome.browser.download.items.OfflineContentAggregatorFactory;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.ui.messages.snackbar.Snackbar;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager.SnackbarManageable;
import org.chromium.components.browser_ui.settings.ChromeSwitchPreference;
import org.chromium.components.browser_ui.settings.SettingsUtils;
import org.chromium.components.offline_items_collection.ContentId;
import org.chromium.components.offline_items_collection.OfflineContentProvider;
import org.chromium.components.offline_items_collection.OfflineItem;
import org.chromium.components.offline_items_collection.UpdateDelta;

import java.util.ArrayList;
import java.util.List;
import java.util.Set;

public class BraveDownloadSettings extends DownloadSettings
        implements Preference.OnPreferenceChangeListener {
    private static final String PREF_AUTOMATICALLY_OPEN_WHEN_POSSIBLE =
            "automatically_open_when_possible";
    public static final String PREF_LOCATION_PROMPT_ENABLED = "location_prompt_enabled";

    @VisibleForTesting
    public static final String PREF_DOWNLOAD_PROGRESS_NOTIFICATION_BUBBLE =
            "download_progress_notification_bubble";

    private static final String PREF_ENABLE_PARALLEL_DOWNLOADING = "enable_parallel_downloading";
    private static final String PARALLEL_DOWNLOADING = "ParallelDownloading";

    private ChromeSwitchPreference mAutomaticallyOpenWhenPossiblePref;
    private ChromeSwitchPreference mDownloadProgressNotificationBubblePref;
    private ChromeSwitchPreference mParallelDownloadingPref;

    private static final String PREF_CLEAR_DOWNLOADS_LIST = "clear_downloads_list";
    private static final String PREF_DELETE_ALL_DOWNLOADED_FILES = "delete_all_downloaded_files";

    private Preference mClearDownloadsListPref;
    private Preference mDeleteAllDownloadedFilesPref;

    private final OfflineContentProvider.Observer mDownloadsObserver =
            new OfflineContentProvider.Observer() {
                @Override
                public void onItemsAdded(List<OfflineItem> items) {
                    scheduleUpdateDownloadActions();
                }

                @Override
                public void onItemRemoved(ContentId id) {
                    scheduleUpdateDownloadActions();
                }

                @Override
                public void onItemUpdated(OfflineItem item, @Nullable UpdateDelta updateDelta) {
                    // A progress tick does not change what the rows offer, only a new state does.
                    if (updateDelta == null || updateDelta.stateChanged) {
                        scheduleUpdateDownloadActions();
                    }
                }
            };

    private final BraveDownloadHiddenStore.Observer mHiddenObserver =
            this::scheduleUpdateDownloadActions;

    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private boolean mUpdateScheduled;

    @Override
    public void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        SettingsUtils.addPreferencesFromResource(this, R.xml.brave_download_preferences);

        mAutomaticallyOpenWhenPossiblePref =
                (ChromeSwitchPreference) findPreference(PREF_AUTOMATICALLY_OPEN_WHEN_POSSIBLE);
        mAutomaticallyOpenWhenPossiblePref.setOnPreferenceChangeListener(this);

        mDownloadProgressNotificationBubblePref =
                (ChromeSwitchPreference) findPreference(PREF_DOWNLOAD_PROGRESS_NOTIFICATION_BUBBLE);
        mDownloadProgressNotificationBubblePref.setOnPreferenceChangeListener(this);

        mParallelDownloadingPref =
                (ChromeSwitchPreference) findPreference(PREF_ENABLE_PARALLEL_DOWNLOADING);
        mParallelDownloadingPref.setOnPreferenceChangeListener(this);

        mClearDownloadsListPref = findPreference(PREF_CLEAR_DOWNLOADS_LIST);
        mClearDownloadsListPref.setOnPreferenceClickListener(
                preference -> {
                    clearDownloadsList();
                    return true;
                });

        mDeleteAllDownloadedFilesPref = findPreference(PREF_DELETE_ALL_DOWNLOADED_FILES);
        mDeleteAllDownloadedFilesPref.setOnPreferenceClickListener(
                preference -> {
                    deleteAllDownloadedFiles();
                    return true;
                });

        ChromeSwitchPreference locationPromptEnabledPref =
                (ChromeSwitchPreference) findPreference(PREF_LOCATION_PROMPT_ENABLED);
        if (locationPromptEnabledPref != null) {
            locationPromptEnabledPref.setVisible(true);
            locationPromptEnabledPref.setOnPreferenceChangeListener(this);
        }
    }

    @Override
    public void onResume() {
        super.onResume();
        updateDownloadSettings();
        OfflineContentAggregatorFactory.get().addObserver(mDownloadsObserver);
        BraveDownloadHiddenStore.addObserver(mHiddenObserver);
        updateDownloadActions();
    }

    @Override
    public void onPause() {
        mHandler.removeCallbacksAndMessages(null);
        mUpdateScheduled = false;
        OfflineContentAggregatorFactory.get().removeObserver(mDownloadsObserver);
        BraveDownloadHiddenStore.removeObserver(mHiddenObserver);
        super.onPause();
    }

    /**
     * A download that is running reports progress often, so update the rows at most twice a second.
     */
    private void scheduleUpdateDownloadActions() {
        if (mUpdateScheduled) return;
        mUpdateScheduled = true;
        mHandler.postDelayed(
                () -> {
                    mUpdateScheduled = false;
                    updateDownloadActions();
                },
                500);
    }

    /**
     * Enables Clear downloads list while a completed download is still listed, and Delete all
     * downloaded files while a completed download exists, including cleared ones.
     */
    private void updateDownloadActions() {
        OfflineContentAggregatorFactory.get()
                .getAllItems(
                        items -> {
                            if (!isAdded()) return;
                            if (!items.isEmpty()) BraveDownloadHiddenStore.retainOnly(items);
                            int listed = 0;
                            int deletable = 0;
                            for (OfflineItem item : items) {
                                if (!BraveDownloadDeleteSelection.isDeletable(item)) continue;
                                deletable++;
                                if (!BraveDownloadHiddenStore.isHidden(item)) listed++;
                            }
                            mClearDownloadsListPref.setEnabled(listed > 0);
                            mDeleteAllDownloadedFilesPref.setEnabled(deletable > 0);
                        });
    }

    /** Hides every listed completed download. The files stay on the device. */
    private void clearDownloadsList() {
        OfflineContentAggregatorFactory.get()
                .getAllItems(
                        items -> {
                            if (!isAdded() || !canShowUndoSnackbar()) return;
                            List<OfflineItem> listed = new ArrayList<>();
                            for (OfflineItem item : items) {
                                if (BraveDownloadDeleteSelection.isDeletable(item)
                                        && !BraveDownloadHiddenStore.isHidden(item)) {
                                    listed.add(item);
                                }
                            }
                            List<OfflineItem> cleared =
                                    new ArrayList<>(BraveDownloadHiddenStore.hide(listed));
                            if (cleared.isEmpty()) return;
                            showUndoSnackbar(
                                    cleared,
                                    R.string.download_cleared_single_message,
                                    R.string.download_cleared_multiple_message,
                                    /* destructive= */ false,
                                    keep -> {
                                        if (!keep) BraveDownloadHiddenStore.unhide(cleared);
                                        updateDownloadActions();
                                    });
                            updateDownloadActions();
                        });
    }

    /** Deletes every completed download and its file, including cleared ones, unless undone. */
    private void deleteAllDownloadedFiles() {
        OfflineContentAggregatorFactory.get()
                .getAllItems(
                        items -> {
                            if (!isAdded() || !canShowUndoSnackbar()) return;
                            List<OfflineItem> doomed = new ArrayList<>();
                            for (OfflineItem item : items) {
                                if (BraveDownloadDeleteSelection.isDeletable(item)) {
                                    doomed.add(item);
                                }
                            }
                            if (doomed.isEmpty()) return;
                            // Hide them, in memory only, so they look gone while the user can
                            // still undo. If the process dies first, they show up again.
                            BraveDownloadHiddenStore.markPendingDelete(doomed);
                            showUndoSnackbar(
                                    doomed,
                                    R.string.delete_message,
                                    R.string.download_deleted_multiple_message,
                                    /* destructive= */ true,
                                    keep -> {
                                        if (keep) {
                                            // They stay hidden until the provider reports each
                                            // one gone, so they do not flash back into the list.
                                            // Like the Downloads page, also remove other
                                            // entries that point at the same file.
                                            Set<ContentId> toRemove =
                                                    BraveDownloadDeleteSelection.idsToRemove(
                                                            doomed, items);
                                            for (ContentId id : toRemove) {
                                                OfflineContentAggregatorFactory.get()
                                                        .removeItem(id);
                                            }
                                            // Like the Downloads page, forget them as cleared.
                                            BraveDownloadHiddenStore.unhide(doomed);
                                        } else {
                                            BraveDownloadHiddenStore.cancelPendingDelete(doomed);
                                        }
                                        updateDownloadActions();
                                    });
                            updateDownloadActions();
                        });
    }

    private @Nullable SnackbarManager getSnackbarManager() {
        return getActivity() instanceof SnackbarManageable manageable
                ? manageable.getSnackbarManager()
                : null;
    }

    /** Whether an Undo snackbar can be shown now. Without one, a clear or delete is not started. */
    private boolean canShowUndoSnackbar() {
        SnackbarManager manager = getSnackbarManager();
        return manager != null && manager.canShowSnackbar();
    }

    /**
     * Shows an undo snackbar. {@code done} receives {@code false} if the user tapped Undo and
     * {@code true} once the snackbar went away without an action. The caller must have checked
     * {@link #canShowUndoSnackbar()} in the same task. {@code destructive} only picks the metric
     * id.
     */
    private void showUndoSnackbar(
            List<OfflineItem> items,
            int singleTemplate,
            int multipleTemplate,
            boolean destructive,
            Callback<Boolean> done) {
        new BraveUndoSnackbar(assumeNonNull(getSnackbarManager()))
                .show(
                        items,
                        getString(singleTemplate),
                        getString(multipleTemplate),
                        getString(R.string.undo),
                        destructive ? Snackbar.UMA_DOWNLOAD_DELETE_UNDO : Snackbar.UMA_UNKNOWN,
                        done);
    }

    private void updateDownloadSettings() {
        boolean automaticallyOpenWhenPossible =
                ChromeSharedPreferences.getInstance()
                        .readBoolean(
                                BravePreferenceKeys
                                        .BRAVE_DOWNLOADS_AUTOMATICALLY_OPEN_WHEN_POSSIBLE,
                                true);
        mAutomaticallyOpenWhenPossiblePref.setChecked(automaticallyOpenWhenPossible);

        boolean downloadProgressNotificationBubble =
                ChromeSharedPreferences.getInstance()
                        .readBoolean(
                                BravePreferenceKeys
                                        .BRAVE_DOWNLOADS_DOWNLOAD_PROGRESS_NOTIFICATION_BUBBLE,
                                true);
        mDownloadProgressNotificationBubblePref.setChecked(downloadProgressNotificationBubble);

        boolean isParallelDownloadingEnabled = ChromeFeatureList.isEnabled(PARALLEL_DOWNLOADING);
        mParallelDownloadingPref.setChecked(isParallelDownloadingEnabled);
    }

    // Preference.OnPreferenceChangeListener implementation.
    @Override
    public boolean onPreferenceChange(Preference preference, Object newValue) {
        if (PREF_AUTOMATICALLY_OPEN_WHEN_POSSIBLE.equals(preference.getKey())) {
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(
                            BravePreferenceKeys.BRAVE_DOWNLOADS_AUTOMATICALLY_OPEN_WHEN_POSSIBLE,
                            (boolean) newValue);
        } else if (PREF_DOWNLOAD_PROGRESS_NOTIFICATION_BUBBLE.equals(preference.getKey())) {
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(
                            BravePreferenceKeys
                                    .BRAVE_DOWNLOADS_DOWNLOAD_PROGRESS_NOTIFICATION_BUBBLE,
                            (boolean) newValue);
        } else if (PREF_ENABLE_PARALLEL_DOWNLOADING.equals(preference.getKey())) {
            BraveFeatureUtil.enableFeature(
                    BraveFeatureList.ENABLE_PARALLEL_DOWNLOADING, (boolean) newValue, false);
            BraveRelaunchUtils.askForRelaunch(getActivity());
        }
        return super.onPreferenceChange(preference, newValue);
    }

    @Override
    public String getMainMenuKey() {
        return "brave_downloads";
    }
}
