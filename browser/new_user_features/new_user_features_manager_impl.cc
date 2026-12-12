/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/new_user_features/new_user_features_manager_impl.h"

#include <string_view>

#include "base/containers/flat_map.h"
#include "base/containers/map_util.h"
#include "base/feature_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/metrics/field_trial_params.h"
#include "base/no_destructor.h"
#include "brave/browser/brave_browser_features.h"
#include "brave/browser/brave_stats/first_run_util.h"
#include "brave/browser/new_user_features/features.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/new_user_features/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/common/features.h"
#endif

namespace new_user_features {

namespace {

struct NewUserFeature {
  raw_ref<const base::Feature> feature;
  // If null, the feature is treated as only applying to first run users.
  raw_ptr<const base::FeatureParam<bool>> new_user_only_param;
};

using NewUserFeatureMap = base::flat_map<std::string_view, NewUserFeature>;

const NewUserFeatureMap& GetNewUserFeatures() {
  static const base::NoDestructor<NewUserFeatureMap> kNewUserFeatures(
      NewUserFeatureMap{
          {features::kNewUserFeaturesTest.name,
           {raw_ref(features::kNewUserFeaturesTest),
            &features::kNewUserFeaturesTestNewUserOnly}},
#if BUILDFLAG(ENABLE_AI_CHAT)
          {ai_chat::features::kShowAIChatInputOnNewTabPage.name,
           {raw_ref(ai_chat::features::kShowAIChatInputOnNewTabPage),
            &ai_chat::features::kShowAIChatInputOnNewTabPageDayZero}},
#endif
#if BUILDFLAG(IS_ANDROID)
          {::features::kQuickSearchLite.name,
           {raw_ref(::features::kQuickSearchLite),
            &::features::kQuickSearchLiteNewUserOnly}},
          {::features::kQuickSearchControlParam.name,
           {raw_ref(::features::kQuickSearchControlParam), nullptr}},
          {::features::kOnboardingCustomizeStepLeft.name,
           {raw_ref(::features::kOnboardingCustomizeStepLeft),
            &::features::kOnboardingCustomizeStepLeftNewUserOnly}},
          {::features::kOnboardingCustomizeStepRight.name,
           {raw_ref(::features::kOnboardingCustomizeStepRight),
            &::features::kOnboardingCustomizeStepRightNewUserOnly}},
#endif
      });
  return *kNewUserFeatures;
}

}  // namespace

NewUserFeaturesManagerImpl::NewUserFeaturesManagerImpl(PrefService& local_state)
    : NewUserFeaturesManagerImpl(local_state,
                                 brave_stats::IsFirstRun(&local_state)) {}

NewUserFeaturesManagerImpl::NewUserFeaturesManagerImpl(PrefService& local_state,
                                                       bool is_first_run)
    : local_state_(local_state) {
  if (!is_first_run) {
    return;
  }

  ScopedDictPrefUpdate update(&local_state_.get(), prefs::kEnabledAtFirstRun);
  for (const auto& [name, entry] : GetNewUserFeatures()) {
    if (update->contains(name)) {
      continue;
    }
    if (!base::FeatureList::IsEnabled(*entry.feature)) {
      continue;
    }
    // If the "new user only" param is false, the feature applies to new and
    // existing users like a normal feature, so it isn't recorded.
    if (entry.new_user_only_param && !entry.new_user_only_param->Get()) {
      continue;
    }
    update->Set(name, true);
  }
}

NewUserFeaturesManagerImpl::~NewUserFeaturesManagerImpl() = default;

bool NewUserFeaturesManagerImpl::IsFeatureEnabled(
    const base::Feature& feature) const {
  return IsFeatureEnabled(std::string_view(feature.name));
}

bool NewUserFeaturesManagerImpl::IsFeatureEnabled(
    std::string_view feature_name) const {
  const NewUserFeature* entry =
      base::FindOrNull(GetNewUserFeatures(), feature_name);
  if (!entry) {
    return false;
  }
  return NewUserFeaturesManager::IsFeatureEnabled(
      &local_state_.get(), *entry->feature, entry->new_user_only_param);
}

}  // namespace new_user_features
