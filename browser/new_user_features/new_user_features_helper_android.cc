/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <string>

#include "base/android/jni_string.h"
#include "base/check_deref.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/components/new_user_features/new_user_features_manager.h"
#include "brave/components/new_user_features/pref_names.h"
#include "chrome/browser/browser_process.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "brave/android/java/org/chromium/chrome/browser/new_user_features/jni_headers/NewUserFeaturesHelper_jni.h"

static bool JNI_NewUserFeaturesHelper_IsFeatureEnabled(
    const std::string& feature_name) {
  return CHECK_DEREF(g_brave_browser_process->new_user_features_manager())
      .IsFeatureEnabled(feature_name);
}

static void JNI_NewUserFeaturesHelper_MigrateDayZeroVariant(
    const std::string& feature_name) {
  ScopedDictPrefUpdate update(g_browser_process->local_state(),
                              new_user_features::prefs::kEnabledAtFirstRun);
  update->Set(feature_name, true);
}

DEFINE_JNI(NewUserFeaturesHelper)
