# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "ManageSyncSettings",
    # Make mSyncTypeSwitchPreferencesMap protected so BraveManageSyncSettings
    # can register the AI Chat toggle. Replaces the bytecode visibility tweak.
    java.field("mSyncTypeSwitchPreferencesMap", visibility = java.PROTECTED),
    # Expose mGoogleActivityControls and mSyncEncryption to the Brave subclass
    #
    # BraveManageSyncSettings removes both preferences from the screen. Replaces
    # BraveManageSyncSettingsClassAdapter, which used to widen these fields and
    # delete the subclass copies that shadowed them.
    java.field("mGoogleActivityControls", visibility = java.PROTECTED),
    # Expose mGoogleActivityControls and mSyncEncryption to the Brave subclass
    #
    # BraveManageSyncSettings removes both preferences from the screen. Replaces
    # BraveManageSyncSettingsClassAdapter, which used to widen these fields and
    # delete the subclass copies that shadowed them.
    java.field("mSyncEncryption", visibility = java.PROTECTED),
    java.method(
        "onPreferenceChange",
        # Skip the isUsingExplicitPassphrase() block in onPreferenceChange()
        #
        # It suppresses the "addresses not encrypted" warning, which is not
        # applicable to Brave's sync model.
        java.statement(
            "if (mSyncService.isUsingExplicitPassphrase()",
            insert_before = "if (false)  // Suppress the \"addresses not encrypted\" warning (not applicable to Brave's sync model).",
        ),
    ),
    # Skip initializing the central account card when there is no primary account
    #
    # Brave Sync does not use a Google account, so getPrimaryAccountInfo() is
    # null here and the assumeNonNull() passed to initialize() is a no-op at
    # runtime. BraveManageSyncSettings drops this card anyway, but it can only
    # do so after super.onCreatePreferences() has returned, and initialize()
    # dereferences the account eagerly instead of at bind time.
    java.method("setupCentralAccountCardPreference", prepend = """if (getIdentityManager(profile).getPrimaryAccountInfo() == null) {
    return;
}"""),
    # Never treat the page as signed out
    #
    # Brave Sync has no Chromium primary account, so hasPrimaryAccount() is
    # always false. Upstream now uses that to skip inflating the page in
    # onCreatePreferences() and to finish it outright in onStart(), which
    # leaves BraveManageSyncSettings with a null preference screen. Returning
    # false restores the unconditional inflation this page had before.
    java.method("isSignedOut", prepend = "if (true) return false;  // Brave Sync never has a Chromium primary account."),
    java.method(
        "updateSyncPreferences",
        # Use an account with stub AccountInfo for primaryAccount in updateSyncPreferences
        #
        # This forces the signed-in account name passed to
        # onGoogleActivityControlsClicked to be a stub "none" string, keeping Brave's Google
        # account details out of the activity controls flow.
        re.match(
            re.literal("primaryAccount = getIdentityManager().getPrimaryAccountInfo()"),
            replace = "primaryAccount = new AccountInfo.Builder(\"\", new org.chromium.google_apis.gaia.GaiaId(\"none\")).build()",
        ),
    ),
)
