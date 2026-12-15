// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ofac_regions/ofac_regions_service.h"

#include <optional>
#include <utility>
#include <vector>

#include "base/strings/string_util.h"
#include "base/values.h"
#include "brave/components/ofac_regions/ofac_regions_constants.h"
#include "brave/components/ofac_regions/ofac_regions_parser.h"
#include "brave/components/ofac_regions/pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"

namespace ofac_regions {

namespace {

base::flat_set<std::string> BuildDefaultCountryCodes() {
  std::vector<std::string> codes;
  codes.reserve(kDefaultOfacSanctionedCountryCodes.size());
  for (std::string_view code : kDefaultOfacSanctionedCountryCodes) {
    codes.emplace_back(code);
  }
  return base::flat_set<std::string>(std::move(codes));
}

}  // namespace

OfacRegionsService* OfacRegionsService::GetInstance() {
  static base::NoDestructor<OfacRegionsService> instance;
  return instance.get();
}

void OfacRegionsService::RegisterLocalStatePrefs(PrefRegistrySimple* registry) {
  registry->RegisterListPref(prefs::kSanctionedCountries);
}

OfacRegionsService::OfacRegionsService()
    : sanctioned_countries_(BuildDefaultCountryCodes()) {}

OfacRegionsService::~OfacRegionsService() = default;

void OfacRegionsService::Initialize(PrefService* local_state) {
  local_state_ = local_state;
  if (!local_state_ ||
      !local_state_->GetUserPrefValue(prefs::kSanctionedCountries)) {
    return;
  }

  const base::ListValue& stored_list =
      local_state_->GetList(prefs::kSanctionedCountries);
  std::vector<std::string> codes;
  codes.reserve(stored_list.size());
  for (const base::Value& entry : stored_list) {
    if (!entry.is_string()) {
      continue;
    }
    const std::string& code = entry.GetString();
    if (code.empty() || !base::IsStringASCII(code)) {
      continue;
    }
    codes.push_back(base::ToUpperASCII(code));
  }

  if (codes.empty()) {
    return;
  }

  base::AutoLock auto_lock(lock_);
  sanctioned_countries_ = base::flat_set<std::string>(std::move(codes));
}

void OfacRegionsService::Shutdown() {
  local_state_ = nullptr;
}

bool OfacRegionsService::IsCountryCodeSanctioned(
    std::string_view country_code) const {
  base::AutoLock auto_lock(lock_);
  return sanctioned_countries_.contains(base::ToUpperASCII(country_code));
}

bool OfacRegionsService::UpdateFromJson(std::string_view json) {
  std::optional<base::flat_set<std::string>> parsed =
      ParseOfacRegionsJson(json);
  if (!parsed) {
    return false;
  }

  base::ListValue persisted_list;
  for (const std::string& code : *parsed) {
    persisted_list.Append(code);
  }

  bool changed = false;
  {
    base::AutoLock auto_lock(lock_);
    changed = (*parsed != sanctioned_countries_);
    sanctioned_countries_ = std::move(*parsed);
  }

  if (local_state_) {
    local_state_->SetList(prefs::kSanctionedCountries,
                          std::move(persisted_list));
  }

  if (changed) {
    on_regions_updated_callbacks_.Notify();
  }

  return true;
}

base::CallbackListSubscription OfacRegionsService::AddOnRegionsUpdatedCallback(
    base::RepeatingClosure callback) {
  return on_regions_updated_callbacks_.Add(std::move(callback));
}

void OfacRegionsService::ResetForTesting() {
  {
    base::AutoLock auto_lock(lock_);
    sanctioned_countries_ = BuildDefaultCountryCodes();
  }
  local_state_ = nullptr;
}

}  // namespace ofac_regions
