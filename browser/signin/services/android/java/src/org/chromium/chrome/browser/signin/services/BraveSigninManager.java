/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.signin.services;

import androidx.annotation.MainThread;

import org.jni_zero.CalledByNative;
import org.jni_zero.JniType;

import org.chromium.base.Callback;
import org.chromium.build.annotations.NullMarked;
import org.chromium.components.prefs.PrefService;
import org.chromium.components.signin.base.CoreAccountInfo;
import org.chromium.components.signin.identitymanager.IdentityManager;
import org.chromium.components.signin.identitymanager.IdentityMutator;
import org.chromium.components.signin.identitymanager.PrimaryAccountEligibility;
import org.chromium.components.signin.metrics.SigninAccessPoint;
import org.chromium.components.signin.metrics.SignoutReason;
import org.chromium.google_apis.gaia.CoreAccountId;

@NullMarked
public class BraveSigninManager implements SigninManager {
    private final IdentityManager mIdentityManager;

    BraveSigninManager(IdentityManager identityManager) {
        mIdentityManager = identityManager;
    }

    @Override
    public boolean isSigninAllowed() {
        return false;
    }

    @Override
    public boolean isSignOutAllowed() {
        return false;
    }

    @Override
    public boolean isSigninSupported(boolean requireUpdatedPlayServices) {
        return false;
    }

    @Override
    public boolean isSwitchAccountAllowed() {
        return false;
    }

    @Override
    public boolean canAddAccount() {
        return false;
    }

    // These report only Google's RestrictSigninToPattern policy, which Brave doesn't set, so they
    // return upstream's answers for an unset policy. Google sign-in is blocked by
    // isSigninAllowed() instead, and NOT_ALLOWED_BY_POLICY would wrongly blame a policy.
    @Override
    public @PrimaryAccountEligibility int getPrimaryAccountEligibility(CoreAccountId accountId) {
        return PrimaryAccountEligibility.ELIGIBLE;
    }

    @Override
    public boolean isPrimaryAccountEligibilityRestrictedByPolicy() {
        return false;
    }

    @Override
    public void setUninstallAccountExtensionsOnSignout(boolean uninstall) {}

    @Override
    public boolean hasSignedInAccountExtensions() {
        return false;
    }

    @Override
    public void signOut(@SignoutReason int signoutSource, Runnable signOutCallback) {}

    @Override
    @MainThread
    public void runAfterOperationInProgress(Runnable runnable) {}

    @Override
    public void removeSignInStateObserver(SignInStateObserver observer) {}

    @Override
    public void addSignInStateObserver(SignInStateObserver observer) {}

    @Override
    public IdentityManager getIdentityManager() {
        return mIdentityManager;
    }

    @Override
    public String extractDomainName(String accountEmail) {
        return "";
    }

    @CalledByNative
    static SigninManager create(
            long nativeSigninManagerAndroid,
            @JniType("PrefService*") PrefService prefService,
            @JniType("signin::IdentityManager*") IdentityManager identityManager,
            IdentityMutator identityMutator) {
        return new BraveSigninManager(identityManager);
    }

    @CalledByNative
    void destroy() {}

    @Override
    public void wipeSyncUserData(Runnable wipeDataCallback) {}

    @Override
    public void signin(
            CoreAccountInfo coreAccountInfo,
            @SigninAccessPoint int accessPoint,
            SignInCallback callback) {}

    @Deprecated
    public void turnOnSyncForTesting(
            CoreAccountInfo coreAccountInfo, @SigninAccessPoint int accessPoint) {}

    @Override
    public boolean getUserAcceptedAccountManagement() {
        return false;
    }

    @Override
    public void setUserAcceptedAccountManagement(boolean acceptedAccountManagement) {}

    @Override
    public void isAccountManaged(CoreAccountInfo account, final Callback<Boolean> callback) {}

    @Override
    public boolean didAccountsFetchSucceed() {
        return false;
    }
}
