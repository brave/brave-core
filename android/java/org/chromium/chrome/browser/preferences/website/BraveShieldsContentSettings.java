/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.preferences.website;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;

import org.chromium.chrome.browser.profiles.Profile;

import java.util.ArrayList;
import java.util.List;

@JNINamespace("chrome::android")
public class BraveShieldsContentSettings {
    public static final String RESOURCE_IDENTIFIER_ADS = "shieldsAds";
    public static final String RESOURCE_IDENTIFIER_TRACKERS = "trackers";
    public static final String RESOURCE_IDENTIFIER_DATA_SAVED = "data_saved";
    public static final String RESOURCE_IDENTIFIER_BRAVE_SHIELDS = "braveShields";
    public static final String RESOURCE_IDENTIFIER_FINGERPRINTING = "fingerprinting";
    public static final String RESOURCE_IDENTIFIER_COOKIES = "shieldsCookies";
    public static final String RESOURCE_IDENTIFIER_REFERRERS = "referrers";
    public static final String RESOURCE_IDENTIFIER_JAVASCRIPTS = "javascript";
    public static final String RESOURCE_IDENTIFIER_HTTPS_UPGRADE = "httpsUpgrade";
    public static final String RESOURCE_IDENTIFIER_FORGET_FIRST_PARTY_STORAGE =
            "forgetFirstPartyStorage";
    public static final String RESOURCE_IDENTIFIER_SAME_DOMAIN_NAVIGATION_ONLY =
            "sameDomainNavigationOnly";
    public static final String RESOURCE_IDENTIFIER_SHRED_SITE_DATA = "shredSiteData";
    public static final String RESOURCE_IDENTIFIER_ALLOW_ELEMENT_BLOCKER_IN_PRIVATE =
            "allowElementBlockerInPrivate";

    public static final String BLOCK_RESOURCE = "block";
    public static final String BLOCK_THIRDPARTY_RESOURCE = "block_third_party";
    public static final String DEFAULT = "default";
    public static final String ALLOW_RESOURCE = "allow";
    public static final String AGGRESSIVE = "aggressive";

    // Auto Shred Modes, must be consistent with brave_shields::mojom::AutoShredMode
    public static final String AUTO_SHRED_MODE_NEVER = "0";
    public static final String AUTO_SHRED_MODE_LAST_TAB_CLOSED = "1";
    public static final String AUTO_SHRED_MODE_APP_EXIT = "2";

    public static final int ALWAYS = 0;
    public static final int ASK = 1;
    public static final int NEVER = 2;

    private long mNativeBraveShieldsContentSettings;
    private final List<BraveShieldsContentSettingsObserver> mBraveShieldsContentSettingsObservers;
    private static BraveShieldsContentSettings sInstance;

    public static BraveShieldsContentSettings getInstance() {
        if (sInstance == null) sInstance = new BraveShieldsContentSettings();
        return sInstance;
    }

    private BraveShieldsContentSettings() {
        mNativeBraveShieldsContentSettings = 0;
        mBraveShieldsContentSettingsObservers =
            new ArrayList<BraveShieldsContentSettingsObserver>();
        init();
    }

    public void addObserver(BraveShieldsContentSettingsObserver observer) {
        mBraveShieldsContentSettingsObservers.add(observer);
    }

    public void removeObserver(BraveShieldsContentSettingsObserver observer) {
        mBraveShieldsContentSettingsObservers.remove(observer);
    }

    private void init() {
        if (mNativeBraveShieldsContentSettings == 0) {
            BraveShieldsContentSettingsJni.get().init(this);
        }
    }

    /**
     * A finalizer is required to ensure that the native object associated with this descriptor gets
     * torn down, otherwise there would be a memory leak.
     */
    @SuppressWarnings("Finalize")
    @Override
    protected void finalize() {
        destroy();
    }

    private void destroy() {
        if (mNativeBraveShieldsContentSettings == 0) {
            return;
        }
        BraveShieldsContentSettingsJni.get().destroy(mNativeBraveShieldsContentSettings);
        mNativeBraveShieldsContentSettings = 0;
    }

    public static void resetCosmeticFilter(String url) {
        BraveShieldsContentSettingsJni.get().resetCosmeticFilter(url);
    }

    public static boolean areAnyBlockedElementsPresent(String url) {
        return BraveShieldsContentSettingsJni.get().areAnyBlockedElementsPresent(url);
    }

    public static void setShields(
            Profile profile,
            String host,
            String resourceIndentifier,
            boolean value,
            boolean fromTopShields) {
        String setting_string = (value ? BLOCK_RESOURCE : ALLOW_RESOURCE);
        if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_BRAVE_SHIELDS)) {
            BraveShieldsContentSettingsJni.get().setBraveShieldsEnabled(value, host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_JAVASCRIPTS)) {
            BraveShieldsContentSettingsJni.get()
                    .setNoScriptControlType(setting_string, host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_FORGET_FIRST_PARTY_STORAGE)) {
            BraveShieldsContentSettingsJni.get()
                    .setForgetFirstPartyStorageEnabled(value, host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_SAME_DOMAIN_NAVIGATION_ONLY)) {
            BraveShieldsContentSettingsJni.get()
                    .setSameDomainNavigationOnlyEnabled(value, host, profile);
        } else if (resourceIndentifier.equals(
                RESOURCE_IDENTIFIER_ALLOW_ELEMENT_BLOCKER_IN_PRIVATE)) {
            BraveShieldsContentSettingsJni.get().setAllowElementBlockerInPrivateModeEnabled(value);
        }
    }

    /**
     * Returns true if the per-site shields settings for siteUrl already match the global defaults.
     */
    public static boolean siteMatchesDefaults(Profile profile, String siteUrl) {
        if (BraveShieldsContentSettingsJni.get().isBraveShieldsEnabled(siteUrl, profile)
                != BraveShieldsContentSettingsJni.get().isBraveShieldsEnabled("", profile)) {
            return false;
        }
        if (!BraveShieldsContentSettingsJni.get()
                .getNoScriptControlType(siteUrl, profile)
                .equals(BraveShieldsContentSettingsJni.get().getNoScriptControlType("", profile))) {
            return false;
        }
        if (BraveShieldsContentSettingsJni.get().getForgetFirstPartyStorageEnabled(siteUrl, profile)
                != BraveShieldsContentSettingsJni.get()
                        .getForgetFirstPartyStorageEnabled("", profile)) {
            return false;
        }
        if (BraveShieldsContentSettingsJni.get()
                        .getSameDomainNavigationOnlyEnabled(siteUrl, profile)
                != BraveShieldsContentSettingsJni.get()
                        .getSameDomainNavigationOnlyEnabled("", profile)) {
            return false;
        }
        if (!BraveShieldsContentSettingsJni.get()
                .getFingerprintingControlType(siteUrl, profile)
                .equals(
                        BraveShieldsContentSettingsJni.get()
                                .getFingerprintingControlType("", profile))) {
            return false;
        }
        if (!BraveShieldsContentSettingsJni.get()
                .getHttpsUpgradeControlType(siteUrl, profile)
                .equals(
                        BraveShieldsContentSettingsJni.get()
                                .getHttpsUpgradeControlType("", profile))) {
            return false;
        }
        if (!BraveShieldsContentSettingsJni.get()
                .getCookieControlType(siteUrl, profile)
                .equals(BraveShieldsContentSettingsJni.get().getCookieControlType("", profile))) {
            return false;
        }
        if (!BraveShieldsContentSettingsJni.get()
                .getCosmeticFilteringControlType(siteUrl, profile)
                .equals(
                        BraveShieldsContentSettingsJni.get()
                                .getCosmeticFilteringControlType("", profile))) {
            return false;
        }
        if (!BraveShieldsContentSettingsJni.get()
                .getAdControlType(siteUrl, profile)
                .equals(BraveShieldsContentSettingsJni.get().getAdControlType("", profile))) {
            return false;
        }
        return true;
    }

    /**
     * Resets all per-site shields settings for the given URL, so the site follows the global
     * defaults from this point on -- including any changed later -- rather than freezing in
     * whatever the defaults happened to be at the moment of the reset.
     */
    public static void resetSiteToDefaults(Profile profile, String siteUrl) {
        BraveShieldsContentSettingsJni.get().resetSiteToDefaults(siteUrl, profile);
    }

    public static void setShieldsValue(
            Profile profile,
            String host,
            String resourceIndentifier,
            String settingOption,
            boolean fromTopShields) {
        if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_FINGERPRINTING)) {
            BraveShieldsContentSettingsJni.get()
                    .setFingerprintingControlType(settingOption, host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_HTTPS_UPGRADE)) {
            BraveShieldsContentSettingsJni.get()
                    .setHttpsUpgradeControlType(settingOption, host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_COOKIES)) {
            BraveShieldsContentSettingsJni.get().setCookieControlType(settingOption, host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_TRACKERS)) {
            BraveShieldsContentSettingsJni.get()
                    .setCosmeticFilteringControlType(
                            DEFAULT.equals(settingOption)
                                    ? BLOCK_THIRDPARTY_RESOURCE
                                    : settingOption,
                            host,
                            profile);
            BraveShieldsContentSettingsJni.get()
                    .setAdControlType(
                            BLOCK_THIRDPARTY_RESOURCE.equals(settingOption)
                                    ? DEFAULT
                                    : settingOption,
                            host,
                            profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_SHRED_SITE_DATA)) {
            BraveShieldsContentSettingsJni.get()
                    .setAutoShredMode(Integer.parseInt(settingOption), host, profile);
        }
    }

    public static boolean getShields(Profile profile, String host, String resourceIndentifier) {
        String settings = BLOCK_RESOURCE;
        if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_BRAVE_SHIELDS)) {
            return BraveShieldsContentSettingsJni.get().isBraveShieldsEnabled(host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_JAVASCRIPTS)) {
            settings = BraveShieldsContentSettingsJni.get().getNoScriptControlType(host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_FORGET_FIRST_PARTY_STORAGE)) {
            return BraveShieldsContentSettingsJni.get()
                    .getForgetFirstPartyStorageEnabled(host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_SAME_DOMAIN_NAVIGATION_ONLY)) {
            return BraveShieldsContentSettingsJni.get()
                    .getSameDomainNavigationOnlyEnabled(host, profile);
        } else if (resourceIndentifier.equals(
                RESOURCE_IDENTIFIER_ALLOW_ELEMENT_BLOCKER_IN_PRIVATE)) {
            return BraveShieldsContentSettingsJni.get()
                    .getAllowElementBlockerInPrivateModeEnabled();
        }

        return !settings.equals(ALLOW_RESOURCE);
    }

    public static String getShieldsValue(Profile profile, String host, String resourceIndentifier) {
        String settings = BLOCK_RESOURCE;
        if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_FINGERPRINTING)) {
            settings = BraveShieldsContentSettingsJni.get().getFingerprintingControlType(
                    host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_HTTPS_UPGRADE)) {
            settings =
                    BraveShieldsContentSettingsJni.get().getHttpsUpgradeControlType(host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_COOKIES)) {
            settings = BraveShieldsContentSettingsJni.get().getCookieControlType(host, profile);
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_TRACKERS)) {
            settings = BraveShieldsContentSettingsJni.get().getCosmeticFilteringControlType(
                    host, profile);
            if (settings.equals(BLOCK_THIRDPARTY_RESOURCE)) {
                settings = DEFAULT;
            }
        } else if (resourceIndentifier.equals(RESOURCE_IDENTIFIER_SHRED_SITE_DATA)) {
            int mode = BraveShieldsContentSettingsJni.get().getAutoShredMode(host, profile);
            settings = Integer.toString(mode);
        }
        return settings;
    }

    public static void setAutoShredPref(Profile profile, String value) {
        setShieldsValue(
                profile,
                "",
                BraveShieldsContentSettings.RESOURCE_IDENTIFIER_SHRED_SITE_DATA,
                value,
                false);
    }

    public static void setFingerprintingPref(Profile profile, String value) {
        setShieldsValue(
                profile,
                "",
                BraveShieldsContentSettings.RESOURCE_IDENTIFIER_FINGERPRINTING,
                value,
                false);
    }

    public static void setHttpsUpgradePref(Profile profile, String value) {
        setShieldsValue(
                profile,
                "",
                BraveShieldsContentSettings.RESOURCE_IDENTIFIER_HTTPS_UPGRADE,
                value,
                false);
    }

    public static void setCookiesPref(Profile profile, String value) {
        setShieldsValue(
                profile, "", BraveShieldsContentSettings.RESOURCE_IDENTIFIER_COOKIES, value, false);
    }

    public static void setTrackersPref(Profile profile, String value) {
        setShieldsValue(
                profile,
                "",
                BraveShieldsContentSettings.RESOURCE_IDENTIFIER_TRACKERS,
                value,
                false);
    }

    public static void setJavascriptPref(Profile profile, boolean value) {
        setShields(
                profile,
                "",
                BraveShieldsContentSettings.RESOURCE_IDENTIFIER_JAVASCRIPTS,
                value,
                false);
    }

    public static void setForgetFirstPartyStoragePref(Profile profile, boolean value) {
        setShields(
                profile,
                "",
                BraveShieldsContentSettings.RESOURCE_IDENTIFIER_FORGET_FIRST_PARTY_STORAGE,
                value,
                false);
    }

    public static void setSameDomainNavigationOnlyPref(Profile profile, boolean value) {
        setShields(
                profile,
                "",
                BraveShieldsContentSettings.RESOURCE_IDENTIFIER_SAME_DOMAIN_NAVIGATION_ONLY,
                value,
                false);
    }

    public static void setAllowElementBlockerInPrivateModeEnabledPref(boolean value) {
        setShields(
                null,
                "",
                BraveShieldsContentSettings.RESOURCE_IDENTIFIER_ALLOW_ELEMENT_BLOCKER_IN_PRIVATE,
                value,
                false);
    }

    public static boolean getAllowElementBlockerInPrivateModeEnabledPref() {
        return getShields(
                null,
                "",
                BraveShieldsContentSettings.RESOURCE_IDENTIFIER_ALLOW_ELEMENT_BLOCKER_IN_PRIVATE);
    }

    public static boolean getJavascriptPref(Profile profile) {
        return getShields(profile, "", BraveShieldsContentSettings.RESOURCE_IDENTIFIER_JAVASCRIPTS);
    }

    public static String getTrackersPref(Profile profile) {
        return getShieldsValue(
                profile, "", BraveShieldsContentSettings.RESOURCE_IDENTIFIER_TRACKERS);
    }

    public static String getAutoShredPref(Profile profile) {
        return getShieldsValue(
                profile, "", BraveShieldsContentSettings.RESOURCE_IDENTIFIER_SHRED_SITE_DATA);
    }

    public static String getFingerprintingPref(Profile profile) {
        return getShieldsValue(
                profile, "", BraveShieldsContentSettings.RESOURCE_IDENTIFIER_FINGERPRINTING);
    }

    public static String getHttpsUpgradePref(Profile profile) {
        return getShieldsValue(
                profile, "", BraveShieldsContentSettings.RESOURCE_IDENTIFIER_HTTPS_UPGRADE);
    }

    public static boolean getForgetFirstPartyStoragePref(Profile profile) {
        return getShields(
                profile,
                "",
                BraveShieldsContentSettings.RESOURCE_IDENTIFIER_FORGET_FIRST_PARTY_STORAGE);
    }

    public static boolean getSameDomainNavigationOnlyPref(Profile profile) {
        return getShields(
                profile,
                "",
                BraveShieldsContentSettings.RESOURCE_IDENTIFIER_SAME_DOMAIN_NAVIGATION_ONLY);
    }

    public static boolean isShredBrowsingHistoryEnabled(Profile profile) {
        return BraveShieldsContentSettingsJni.get().isShredBrowsingHistoryEnabled(profile);
    }

    public static void setShredBrowsingHistoryEnabled(boolean enabled, Profile profile) {
        BraveShieldsContentSettingsJni.get().setShredBrowsingHistory(enabled, profile);
    }

    @CalledByNative
    private void setNativePtr(long nativePtr) {
        assert mNativeBraveShieldsContentSettings == 0;
        mNativeBraveShieldsContentSettings = nativePtr;
    }

    @CalledByNative
    private void blockedEvent(int tabId, String blockType, String subresource) {
        for (BraveShieldsContentSettingsObserver observer : mBraveShieldsContentSettingsObservers) {
            observer.blockEvent(tabId, blockType, subresource);
        }
    }

    @CalledByNative
    private void savedBandwidth(long savings) {
        for (BraveShieldsContentSettingsObserver observer : mBraveShieldsContentSettingsObservers) {
            observer.savedBandwidth(savings);
        }
    }

    @NativeMethods
    interface Natives {
        void init(BraveShieldsContentSettings self);
        void destroy(long nativeBraveShieldsContentSettings);

        void setBraveShieldsEnabled(boolean enabled, String url, Profile profile);

        boolean isBraveShieldsEnabled(String url, Profile profile);

        void resetSiteToDefaults(String url, Profile profile);

        void setAdControlType(String type, String url, Profile profile);

        String getAdControlType(String url, Profile profile);

        void setCookieControlType(String type, String url, Profile profile);

        String getCookieControlType(String url, Profile profile);

        void setFingerprintingControlType(String type, String url, Profile profile);

        String getFingerprintingControlType(String url, Profile profile);

        void setHttpsUpgradeControlType(String type, String url, Profile profile);

        String getHttpsUpgradeControlType(String url, Profile profile);

        void setNoScriptControlType(String type, String url, Profile profile);

        String getNoScriptControlType(String url, Profile profile);

        void setForgetFirstPartyStorageEnabled(boolean enabled, String url, Profile profile);

        boolean getForgetFirstPartyStorageEnabled(String url, Profile profile);

        void setSameDomainNavigationOnlyEnabled(boolean enabled, String url, Profile profile);

        boolean getSameDomainNavigationOnlyEnabled(String url, Profile profile);

        void setCosmeticFilteringControlType(String type, String url, Profile profile);

        String getCosmeticFilteringControlType(String url, Profile profile);

        void resetCosmeticFilter(String url);

        boolean areAnyBlockedElementsPresent(String url);

        boolean getAllowElementBlockerInPrivateModeEnabled();

        void setAllowElementBlockerInPrivateModeEnabled(boolean enabled);

        void setAutoShredMode(int mode, String url, Profile profile);

        int getAutoShredMode(String url, Profile profile);

        boolean isShredBrowsingHistoryEnabled(Profile profile);

        void setShredBrowsingHistory(boolean enabled, Profile profile);
    }
}
