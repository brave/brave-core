/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.brave_stats;

import android.util.Pair;
import android.view.View;
import android.widget.TextView;

import org.chromium.base.Log;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.app.BraveActivity;
import org.chromium.chrome.browser.preferences.BravePrefServiceBridge;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.profiles.ProfileManager;
import org.chromium.misc_metrics.mojom.MiscAndroidMetrics;

import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Calendar;
import java.util.Date;
import java.util.List;
import java.util.Locale;

public class BraveStatsUtil {
    public static final short MILLISECONDS_PER_ITEM = 50;
    private static final String TAG = "BraveStatsUtil";
    public static final String STATS_FRAGMENT_TAG = "brave_stats_bottom_sheet_dialog_fragment";

    /*
     * Gets string view of specific time in seconds for Brave stats
     */
    public static Pair<String, String> getBraveStatsStringFromTime(long seconds) {
        String result = "";
        String suffix = "";
        if (seconds > 24 * 60 * 60) {
            result = result + (seconds / (24 * 60 * 60));
            suffix = "d";
        } else if (seconds > 60 * 60) {
            result = result + (seconds / (60 * 60));
            suffix = "h";
        } else if (seconds > 60) {
            result = result + (seconds / 60);
            suffix = "m";
        } else {
            result = result + seconds;
            suffix = "s";
        }
        return new Pair<>(result, suffix);
    }

    public static Pair<String, String> getBraveStatsStringFormNumberPair(
            long number, boolean isBytes) {
        String result = "";
        String suffix = isBytes ? "KB" : "";
        long base = isBytes ? 1024L : 1000L;
        if (number >= base * base * base) {
            result = result + (number / (base * base * base));
            number = number % (base * base * base);
            result = result + "." + (number / (10L * base * base));
            suffix = isBytes ? "GB" : "B";
        } else if (number >= (10L * base * base) && number < (base * base * base)) {
            result = result + (number / (base * base));
            suffix = isBytes ? "MB" : "M";
        } else if (number >= (base * base) && number < (10L * base * base)) {
            result = result + (number / (base * base));
            number = number % (base * base);
            result = result + "." + (number / (100L * base));
            suffix = isBytes ? "MB" : "M";
        } else if (number >= (10L * base) && number < (base * base)) {
            result = result + (number / base);
            suffix = isBytes ? "KB" : "K";
        } else if (number >= base && number < (10L * base)) {
            result = result + (number / base);
            number = number % base;
            result = result + "." + (number / 100L);
            suffix = isBytes ? "KB" : "K";
        } else {
            result = result + number;
        }
        return new Pair<>(result, suffix);
    }

    public static void showBraveStats() {
        try {
            BraveActivity activity = BraveActivity.getBraveActivity();
            BraveStatsBottomSheetDialogFragment braveStatsBottomSheetDialogFragment =
                    BraveStatsBottomSheetDialogFragment.newInstance();
            braveStatsBottomSheetDialogFragment.show(
                    activity.getSupportFragmentManager(), STATS_FRAGMENT_TAG);
            MiscAndroidMetrics miscAndroidMetrics = activity.getMiscAndroidMetrics();
            if (miscAndroidMetrics != null) {
                miscAndroidMetrics.recordPrivacyHubView();
            }
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "showBraveStats", e);
        }
    }

    public static String getCalculatedDate(String dateFormat, int days) {
        Calendar cal = Calendar.getInstance();
        SimpleDateFormat s = new SimpleDateFormat(dateFormat, Locale.getDefault());
        cal.add(Calendar.DAY_OF_YEAR, days);
        return s.format(new Date(cal.getTimeInMillis()));
    }

    public static void updateBraveStatsLayout(View view) {
        TextView mAdsBlockedCountTextView =
                (TextView) view.findViewById(R.id.brave_stats_text_ads_count);
        TextView mDataSavedValueTextView =
                (TextView) view.findViewById(R.id.brave_stats_data_saved_value);
        TextView mEstTimeSavedCountTextView =
                (TextView) view.findViewById(R.id.brave_stats_text_time_count);
        TextView mAdsBlockedCountTextTextView =
                (TextView) view.findViewById(R.id.brave_stats_text_ads_count_text);
        TextView mDataSavedValueTextTextView =
                (TextView) view.findViewById(R.id.brave_stats_data_saved_value_text);
        TextView mEstTimeSavedCountTextTextView =
                (TextView) view.findViewById(R.id.brave_stats_text_time_count_text);

        List<Pair<String, String>> statsPairs = getStatsPairs();

        mAdsBlockedCountTextView.setText(statsPairs.get(0).first);
        mDataSavedValueTextView.setText(statsPairs.get(1).first);
        mEstTimeSavedCountTextView.setText(statsPairs.get(2).first);
        mAdsBlockedCountTextTextView.setText(statsPairs.get(0).second);
        mDataSavedValueTextTextView.setText(statsPairs.get(1).second);
        mEstTimeSavedCountTextTextView.setText(statsPairs.get(2).second);
    }

    public static List<Pair<String, String>> getStatsPairs() {
        List<Pair<String, String>> statsPair = new ArrayList<>();
        Profile mProfile = ProfileManager.getLastUsedRegularProfile();
        long trackersBlockedCount =
                BravePrefServiceBridge.getInstance().getTrackersBlockedCount(mProfile);
        long adsBlockedCount = BravePrefServiceBridge.getInstance().getAdsBlockedCount(mProfile);
        long adsTrackersBlockedCount = trackersBlockedCount + adsBlockedCount;
        long dataSaved = BravePrefServiceBridge.getInstance().getDataSaved(mProfile);
        long estimatedMillisecondsSaved =
                (trackersBlockedCount + adsBlockedCount) * MILLISECONDS_PER_ITEM;

        Pair<String, String> adsTrackersPair =
                getBraveStatsStringFormNumberPair(adsTrackersBlockedCount, false);
        Pair<String, String> dataSavedPair = getBraveStatsStringFormNumberPair(dataSaved, true);
        Pair<String, String> timeSavedPair =
                getBraveStatsStringFromTime(estimatedMillisecondsSaved / 1000);
        statsPair.add(adsTrackersPair);
        statsPair.add(dataSavedPair);
        statsPair.add(timeSavedPair);

        return statsPair;
    }

    public static Pair<String, String> getAdsTrackersBlocked() {
        Profile mProfile = ProfileManager.getLastUsedRegularProfile();
        long trackersBlockedCount =
                BravePrefServiceBridge.getInstance().getTrackersBlockedCount(mProfile);
        long adsBlockedCount = BravePrefServiceBridge.getInstance().getAdsBlockedCount(mProfile);
        long adsTrackersBlockedCount = trackersBlockedCount + adsBlockedCount;

        return getBraveStatsStringFormNumberPair(adsTrackersBlockedCount, false);
    }
}
