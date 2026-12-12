/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_NEW_USER_FEATURES_NEW_USER_FEATURES_MANAGER_IMPL_H_
#define BRAVE_BROWSER_NEW_USER_FEATURES_NEW_USER_FEATURES_MANAGER_IMPL_H_

#include <string_view>

#include "base/memory/raw_ref.h"
#include "brave/components/new_user_features/new_user_features_manager.h"

class PrefService;

namespace new_user_features {

class NewUserFeaturesManagerImpl : public NewUserFeaturesManager {
 public:
  // Records each known new user feature that is enabled for this first run.
  explicit NewUserFeaturesManagerImpl(PrefService& local_state);
  NewUserFeaturesManagerImpl(PrefService& local_state, bool is_first_run);
  NewUserFeaturesManagerImpl(const NewUserFeaturesManagerImpl&) = delete;
  NewUserFeaturesManagerImpl& operator=(const NewUserFeaturesManagerImpl&) =
      delete;
  ~NewUserFeaturesManagerImpl() override;

  using NewUserFeaturesManager::IsFeatureEnabled;

  // NewUserFeaturesManager:
  bool IsFeatureEnabled(const base::Feature& feature) const override;
  bool IsFeatureEnabled(std::string_view feature_name) const override;

 private:
  const raw_ref<PrefService> local_state_;
};

}  // namespace new_user_features

#endif  // BRAVE_BROWSER_NEW_USER_FEATURES_NEW_USER_FEATURES_MANAGER_IMPL_H_
