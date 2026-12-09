/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.sync.settings;

import static org.chromium.build.NullUtil.assertNonNull;

import android.app.Activity;
import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.text.Spannable;
import android.text.SpannableString;
import android.text.style.ForegroundColorSpan;

import androidx.annotation.Nullable;
import androidx.annotation.VisibleForTesting;
import androidx.fragment.app.FragmentManager;
import androidx.preference.Preference;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.CommandLine;
import org.chromium.base.ContextUtils;
import org.chromium.base.Log;
import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.password_manager.settings.ReauthenticationManager;
import org.chromium.components.browser_ui.settings.ChromeSwitchPreference;
import org.chromium.components.browser_ui.settings.search.BaseSearchIndexProvider;
import org.chromium.components.browser_ui.settings.search.SettingsIndexData;
import org.chromium.components.sync.UserSelectableType;
import org.chromium.ui.widget.Toast;

import java.util.Optional;
import java.util.Timer;
import java.util.TimerTask;

public class BraveManageSyncSettings extends ManageSyncSettings {
    private static final String TAG = "BMSS";

    private static final String PREF_SYNC_AI_CHAT = "account_section_ai_chat_toggle";
    private static final String PREF_SYNC_BRAVE_NEWS = "account_section_brave_news_toggle";

    private ChromeSwitchPreference mPrefSyncPasswords;

    private BravePasswordAccessReauthenticationHelper mReauthenticationHelper;

    private Timer mPasswordsSummaryUpdater;
    private static final int RECHECK_VALID_AUTHENTICATION_INTERVAL_MILLIS = 10 * 1000;
    private Boolean mVerboseSyncPasswordsPref = false;
    private static final String VERBOSE_SYNC_PASSWORDS_PREF_COMMAND_LINE_KEY =
            "verbose_sync_passwords_pref";

    // Mirrors ManageSyncSettings.PREF_CENTRAL_ACCOUNT_CARD_PREFERENCE (private there)
    private static final String PREF_CENTRAL_ACCOUNT_CARD_PREFERENCE = "central_account_card";

    // Keys not exposed as public constants in ManageSyncSettings
    private static final String PREF_ACCOUNT_SECTION_HEADER = "account_section_header";
    private static final String PREF_ACCOUNT_SECTION_FOOTER = "account_section_footer";
    private static final String PREF_ACCOUNT_ADVANCED_HEADER = "account_advanced_header";

    private final SettableMonotonicObservableSupplier<String> mBravePageTitle =
            ObservableSuppliers.createMonotonic();

    // Android Runtime for Chrome
    public static final String ARC_FEATURE = "org.chromium.arc";
    public static final String ARC_DEVICE_MANAGEMENT_FEATURE = "org.chromium.arc.device_management";
    private static Optional<Boolean> sIsChromeOSForTesting = Optional.empty();

    private void verboseIfEnabled(String message) {
        if (!mVerboseSyncPasswordsPref) {
            return;
        }
        Log.i(TAG, message);
    }

    @Override
    public MonotonicObservableSupplier<String> getPageTitle() {
        return mBravePageTitle;
    }

    @VisibleForTesting
    @Override
    public void onCreatePreferences(@Nullable Bundle savedInstanceState, String rootKey) {
        super.onCreatePreferences(savedInstanceState, rootKey);

        mBravePageTitle.set(getString(R.string.sync_category_title));

        if (CommandLine.getInstance().hasSwitch(VERBOSE_SYNC_PASSWORDS_PREF_COMMAND_LINE_KEY)) {
            mVerboseSyncPasswordsPref = true;
        }

        getPreferenceScreen().removePreference(mGoogleActivityControls);
        getPreferenceScreen().removePreference(mSyncEncryption);

        // Remove Google-specific preferences not needed for Brave Sync
        removePreferenceByKey(PREF_CENTRAL_ACCOUNT_CARD_PREFERENCE);
        removePreferenceByKey(PREF_ACCOUNT_DATA_DASHBOARD);
        removePreferenceByKey(PREF_SIGN_OUT);
        removePreferenceByKey(PREF_MANAGE_YOUR_GOOGLE_ACCOUNT);
        removePreferenceByKey(PREF_SEARCH_AI_MODE_CONNECTED_APPS);
        removePreferenceByKey(PREF_ACCOUNT_ANDROID_DEVICE_ACCOUNTS);
        removePreferenceByKey(PREF_BATCH_UPLOAD_CARD_PREFERENCE);
        removePreferenceByKey(PREF_IDENTITY_ERROR_CARD_PREFERENCE);
        removePreferenceByKey(PREF_ACCOUNT_SECTION_HEADER);
        removePreferenceByKey(PREF_ACCOUNT_SECTION_FOOTER);
        removePreferenceByKey(PREF_ACCOUNT_ADVANCED_HEADER);

        Preference prefPayments = findPreference(PREF_ACCOUNT_SECTION_PAYMENTS_TOGGLE);
        if (prefPayments != null) prefPayments.setVisible(false);

        Preference prefAutofill = findPreference(PREF_ACCOUNT_SECTION_ADDRESSES_TOGGLE);
        if (prefAutofill != null) prefAutofill.setTitle(R.string.brave_sync_autofill);

        assertNonNull(mSyncTypeSwitchPreferencesMap);
        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_SYNC_AI_CHAT)) {
            ChromeSwitchPreference syncAIChat =
                    new ChromeSwitchPreference(getPreferenceManager().getContext(), null);
            syncAIChat.setKey(PREF_SYNC_AI_CHAT);
            syncAIChat.setTitle(R.string.brave_sync_ai_chat);
            syncAIChat.setPersistent(false);
            syncAIChat.setVisible(true);
            getPreferenceScreen().addPreference(syncAIChat);

            mSyncTypeSwitchPreferencesMap.put(UserSelectableType.AI_CHAT, syncAIChat);
        }

        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_SYNC_BRAVE_NEWS)) {
            ChromeSwitchPreference syncBraveNews =
                    new ChromeSwitchPreference(getPreferenceManager().getContext(), null);
            syncBraveNews.setKey(PREF_SYNC_BRAVE_NEWS);
            syncBraveNews.setTitle(R.string.brave_sync_brave_news);
            syncBraveNews.setPersistent(false);
            syncBraveNews.setVisible(true);
            getPreferenceScreen().addPreference(syncBraveNews);

            mSyncTypeSwitchPreferencesMap.put(UserSelectableType.BRAVE_NEWS, syncBraveNews);
        }

        mPrefSyncPasswords =
                (ChromeSwitchPreference) findPreference(PREF_ACCOUNT_SECTION_PASSWORDS_TOGGLE);
        if (!isRunningOnChromeOS() && mPrefSyncPasswords != null) {
            overrideWithAuthConfirmation(mPrefSyncPasswords);
        }
        updateSyncPasswordsSummary();
    }

    private void removePreferenceByKey(String key) {
        Preference pref = findPreference(key);
        if (pref != null) {
            getPreferenceScreen().removePreference(pref);
        }
    }

    @VisibleForTesting
    public static void setIsRunningOnChromeOSForTesting(Boolean isRunningOnChromeOS) {
        sIsChromeOSForTesting = Optional.of(isRunningOnChromeOS);
    }

    private static Boolean isRunningOnChromeOS() {
        if (sIsChromeOSForTesting.isPresent()) {
            return sIsChromeOSForTesting.get();
        }
        PackageManager pm = ContextUtils.getApplicationContext().getPackageManager();
        return pm.hasSystemFeature(ARC_FEATURE)
                || pm.hasSystemFeature(ARC_DEVICE_MANAGEMENT_FEATURE);
    }

    private void showScreenLockToast() {
        Toast.makeText(
                        ContextUtils.getApplicationContext(),
                        R.string.password_sync_type_set_screen_lock,
                        Toast.LENGTH_LONG)
                .show();
    }

    private void overrideWithAuthConfirmation(ChromeSwitchPreference control) {
        Preference.OnPreferenceChangeListener origSyncListner =
                control.getOnPreferenceChangeListener();

        control.setOnPreferenceChangeListener(
                (Preference preference, Object newValue) -> {
                    assert newValue instanceof Boolean;
                    if ((Boolean) newValue) {
                        verboseIfEnabled("OnPreferenceChange: newValue is true");
                        if (!ReauthenticationManager.isScreenLockSetUp(
                                ContextUtils.getApplicationContext())) {
                            verboseIfEnabled("OnPreferenceChange: no screenlock set up");
                            showScreenLockToast();
                        } else {
                            verboseIfEnabled("OnPreferenceChange: screenlock is set up");
                            try {
                                FragmentManager fragmentManager = this.getParentFragmentManager();

                                if (mReauthenticationHelper == null) {
                                    verboseIfEnabled(
                                            "OnPreferenceChange: screenlock creating auth helper");
                                    mReauthenticationHelper =
                                            new BravePasswordAccessReauthenticationHelper(
                                                    ContextUtils.getApplicationContext(),
                                                    fragmentManager);
                                }

                                verboseIfEnabled("OnPreferenceChange: screenlock invoke reauth");
                                mReauthenticationHelper.reauthenticateWithDescription(
                                        R.string.enabling_password_sync_auth_message,
                                        success -> {
                                            verboseIfEnabled(
                                                    "OnPreferenceChange: screenlock reauth response"
                                                            + " success="
                                                            + success);
                                            if (success) {
                                                verboseIfEnabled(
                                                        "OnPreferenceChange: call original"
                                                                + " onPreferenceChange");
                                                Boolean originalOnPreferenceChangeResult =
                                                        origSyncListner.onPreferenceChange(
                                                                preference, true);
                                                verboseIfEnabled(
                                                        "OnPreferenceChange: original"
                                                                + " onPreferenceChange result="
                                                                + originalOnPreferenceChangeResult);
                                                verboseIfEnabled(
                                                        "OnPreferenceChange: call setChecked(true)"
                                                                + " for control");
                                                control.setChecked(true);

                                                // Authentication will be valid for
                                                // ReauthenticationManager.
                                                // VALID_REAUTHENTICATION_TIME_INTERVAL_MILLIS,
                                                // So schedule re-check operation.
                                                verboseIfEnabled(
                                                        "OnPreferenceChange: call schedule check"
                                                                + " for valid");
                                                scheduleCheckForStillValidAuth();
                                            }
                                        });
                            } catch (java.lang.IllegalStateException ex) {
                                Log.e(
                                        TAG,
                                        "BraveManageSyncSettings.OnPreferenceChange"
                                                + " IllegalStateException ex=",
                                        ex);
                            } catch (Exception ex) {
                                Log.e(TAG, "BraveManageSyncSettings.OnPreferenceChange ex=", ex);
                            }
                        }
                        return false;
                    } else {
                        verboseIfEnabled("OnPreferenceChange: newValue is false");
                        verboseIfEnabled("OnPreferenceChange: call updateSyncPasswordsSummary()");
                        updateSyncPasswordsSummary();
                        Boolean originalOnPreferenceChangeResult =
                                origSyncListner.onPreferenceChange(preference, newValue);
                        verboseIfEnabled(
                                "OnPreferenceChange: original onPreferenceChange result="
                                        + originalOnPreferenceChangeResult);
                        return originalOnPreferenceChangeResult;
                    }
                });
    }

    // See CredentialEditCoordinator.onResumeFragment
    public void onResumeFragment() {
        if (mReauthenticationHelper != null) {
            verboseIfEnabled("onResumeFragment: call onReauthenticationMaybeHappened");
            mReauthenticationHelper.onReauthenticationMaybeHappened();
        } else {
            verboseIfEnabled("onResumeFragment: cannot call onReauthenticationMaybeHappened");
        }
    }

    @Override
    public void onResume() {
        super.onResume();
        onResumeFragment();

        // May happen that person will switch to system settings and enable biometrics/passcode
        // authentication. In this case we must change summary
        updateSyncPasswordsSummary();
    }

    @Override
    public void onDestroy() {
        super.onDestroy();
        // Do not let timer run when we closed the settings
        cleanupPasswordsSummaryUpdater();
    }

    private void updateSyncPasswordsSummary() {
        if (mPrefSyncPasswords == null) return;
        if (ReauthenticationManager.isScreenLockSetUp(ContextUtils.getApplicationContext())) {
            verboseIfEnabled("updateSyncPasswordsSummary: screen lock is set up");
            if (ReauthenticationManager.authenticationStillValid(
                    ReauthenticationManager.ReauthScope.ONE_AT_A_TIME)) {
                verboseIfEnabled("updateSyncPasswordsSummary: auth is still valid");
                mPrefSyncPasswords.setSummaryOff("");
            } else {
                verboseIfEnabled("updateSyncPasswordsSummary: auth is not valid anymore");
                setRedPasswordsSummaryOff(R.string.sync_password_require_auth_summary);
            }
        } else {
            verboseIfEnabled("updateSyncPasswordsSummary: screen lock is not set up");
            setRedPasswordsSummaryOff(R.string.device_require_auth_to_sync_passwords_summary);
        }
    }

    private void setRedPasswordsSummaryOff(int stringId) {
        Spannable summary = new SpannableString(
                ContextUtils.getApplicationContext().getResources().getString(stringId));
        summary.setSpan(
                new ForegroundColorSpan(android.graphics.Color.RED), 0, summary.length(), 0);
        mPrefSyncPasswords.setSummaryOff(summary);
    }

    private void scheduleCheckForStillValidAuth() {
        verboseIfEnabled("scheduleCheckForStillValidAuth");
        // Cancel old timer before creating new. Otherwise when we turn on/off passwords sync for
        // several times, we will have several timer procedures at the same time.
        cleanupPasswordsSummaryUpdater();

        mPasswordsSummaryUpdater = new Timer();
        mPasswordsSummaryUpdater.schedule(
                new TimerTask() {
                    @Override
                    public void run() {
                        Activity activity = getActivity();
                        if (activity != null) {
                            activity.runOnUiThread(new Runnable() {
                                @Override
                                public void run() {
                                    updateSyncPasswordsSummary();
                                }
                            });
                        }
                    }
                },
                0,
                // Will recheck authenticationStillValid once in 10 sec, as auth must be discarded
                // in 60 sec, see ReauthenticationManager. Apart from that call of
                // ReauthenticationHelper.reauthenticate while auth is still valid doesn't cause
                // activity switch and onResume is not invoked. When
                // ReauthenticationHelper.reauthenticate actually asks bio/pattern/code auth,
                // onResume is invoked, and the timer is cancelled.
                RECHECK_VALID_AUTHENTICATION_INTERVAL_MILLIS);
    }

    private void cleanupPasswordsSummaryUpdater() {
        verboseIfEnabled("cleanupPasswordsSummaryUpdater");
        if (mPasswordsSummaryUpdater != null) {
            mPasswordsSummaryUpdater.cancel();
            mPasswordsSummaryUpdater.purge();
            mPasswordsSummaryUpdater = null;
        }
    }

    // The AI Chat and Brave News toggles are created dynamically, and only when
    // their features are enabled, so they are not part of the statically-indexed
    // preferences. Add their entries here when the features are on so they remain
    // searchable.
    public static final BaseSearchIndexProvider SEARCH_INDEX_DATA_PROVIDER =
            new BaseSearchIndexProvider(
                    BraveManageSyncSettings.class.getName(),
                    BaseSearchIndexProvider.INDEX_OPT_OUT) {

                @Override
                public void updateDynamicPreferences(Context context, SettingsIndexData indexData) {
                    if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_SYNC_AI_CHAT)) {
                        indexData.addEntryForKey(
                                ManageSyncSettings.class.getName(),
                                PREF_SYNC_AI_CHAT,
                                R.string.brave_sync_ai_chat);
                    }
                    if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_SYNC_BRAVE_NEWS)) {
                        indexData.addEntryForKey(
                                ManageSyncSettings.class.getName(),
                                PREF_SYNC_BRAVE_NEWS,
                                R.string.brave_sync_brave_news);
                    }
                }
            };
}
