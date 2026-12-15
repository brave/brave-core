// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_SERVICE_H_
#define BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_SERVICE_H_

#include <string>
#include <string_view>

#include "base/callback_list.h"
#include "base/containers/flat_set.h"
#include "base/functional/callback_forward.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/synchronization/lock.h"
#include "base/thread_annotations.h"

class PrefRegistrySimple;
class PrefService;

namespace ofac_regions {

// Browser-process singleton that tracks the active set of OFAC sanctioned
// ISO 3166-1 country codes, persisted in Local State and updated via the
// component updater with a compiled-in fallback list.
class OfacRegionsService {
 public:
  // Returns the process-wide singleton instance.
  static OfacRegionsService* GetInstance();

  // Registers Local State preferences used to persist sanctioned country codes.
  static void RegisterLocalStatePrefs(PrefRegistrySimple* registry);

  OfacRegionsService(const OfacRegionsService&) = delete;
  OfacRegionsService& operator=(const OfacRegionsService&) = delete;

  // Initializes the service with Local State, loading any previously persisted
  // country code list.
  void Initialize(PrefService* local_state);

  // Detaches from Local State during browser shutdown.
  void Shutdown();

  // Returns true if `country_code` is in the active sanctioned set.
  bool IsCountryCodeSanctioned(std::string_view country_code) const;

  // Parses `json` and, if valid, replaces the active sanctioned set, persists
  // it to Local State, and notifies observers when the set changes.
  bool UpdateFromJson(std::string_view json);

  // Registers a callback invoked whenever the active sanctioned set changes.
  base::CallbackListSubscription AddOnRegionsUpdatedCallback(
      base::RepeatingClosure callback);

  // Resets the service back to compiled-in defaults and clears Local State.
  void ResetForTesting();

 private:
  friend class base::NoDestructor<OfacRegionsService>;

  OfacRegionsService();
  ~OfacRegionsService();

  mutable base::Lock lock_;
  base::flat_set<std::string> sanctioned_countries_ GUARDED_BY(lock_);
  raw_ptr<PrefService> local_state_ = nullptr;
  base::RepeatingClosureList on_regions_updated_callbacks_;
};

}  // namespace ofac_regions

#endif  // BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_SERVICE_H_
