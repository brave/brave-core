// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_COMMANDS_BROWSER_ACCELERATOR_PREF_MANAGER_H_
#define BRAVE_COMPONENTS_COMMANDS_BROWSER_ACCELERATOR_PREF_MANAGER_H_

#include <vector>

#include "base/component_export.h"
#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/containers/span.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "ui/base/accelerators/accelerator.h"

namespace commands {

class COMPONENT_EXPORT(COMMANDS_BROWSER) AcceleratorPrefManager {
 public:
  using Accelerators = base::flat_map<int, std::vector<ui::Accelerator>>;

  static void RegisterProfilePrefs(PrefRegistrySimple* registry);

  explicit AcceleratorPrefManager(PrefService* prefs,
                                  base::span<const int> available_command_ids);
  AcceleratorPrefManager(const AcceleratorPrefManager&) = delete;
  AcceleratorPrefManager& operator=(const AcceleratorPrefManager&) = delete;
  ~AcceleratorPrefManager();

  void ClearAccelerators(int command_id);
  void AddAccelerator(int command_id, const ui::Accelerator& accelerator);
  void RemoveAccelerator(int command_id, const ui::Accelerator& accelerator);

  Accelerators GetAccelerators();
  Accelerators GetDefaultAccelerators();
  void SetDefaultAccelerators(const Accelerators& default_accelerators);

  // Moves the stored and default accelerators of `from_command_id` to
  // `to_command_id`, for a command whose ID changed. An existing entry for
  // `to_command_id` wins. The old entry is always removed, so it can't bind to
  // a different command that later gets the same ID.
  void MigrateCommandId(int from_command_id, int to_command_id);

 private:
  raw_ptr<PrefService> prefs_;
  base::flat_set<int> available_command_ids_;
};

}  // namespace commands

#endif  // BRAVE_COMPONENTS_COMMANDS_BROWSER_ACCELERATOR_PREF_MANAGER_H_
