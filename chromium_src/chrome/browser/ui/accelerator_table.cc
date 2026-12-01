/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "base/containers/extend.h"
#include "brave/app/brave_command_ids.h"
#include "brave/components/commander/common/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/ui/actions/command_id_to_action_id.h"

#include <chrome/browser/ui/accelerator_table.cc>

namespace {

constexpr AcceleratorMapping kBraveAcceleratorMap[] = {
    // Ctr+Shift+S (Cmd+Shift+S on Mac)
    {ui::VKEY_S, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN,
     IDC_SHARING_HUB_SCREENSHOT},
    {ui::VKEY_M, ui::EF_CONTROL_DOWN, IDC_TOGGLE_TAB_MUTE},
    // Ctrl+B(or Cmd+B)
    {ui::VKEY_B, ui::EF_PLATFORM_ACCELERATOR, IDC_TOGGLE_SIDEBAR},
    // Ctrl+Alt+T (Cmd+Alt+T on Mac)
    {ui::VKEY_T, ui::EF_PLATFORM_ACCELERATOR | ui::EF_ALT_DOWN,
     IDC_NEW_SPLIT_TAB},
#if BUILDFLAG(IS_MAC)
    // Command-Option-N
    {ui::VKEY_N, ui::EF_ALT_DOWN | ui::EF_PLATFORM_ACCELERATOR,
     IDC_NEW_OFFTHERECORD_WINDOW_TOR},
    // Command-Shift-O. Only enabled in Little Brave windows. On Windows and
    // Linux, Ctrl+Shift+O (Bookmarks Manager) is remapped in those windows by
    // BraveBrowserCommandController instead.
    {ui::VKEY_O, ui::EF_SHIFT_DOWN | ui::EF_PLATFORM_ACCELERATOR,
     IDC_OPEN_LITTLE_BRAVE_IN_BRAVE},
#else
    // Alt-Shift-N
    {ui::VKEY_N, ui::EF_ALT_DOWN | ui::EF_SHIFT_DOWN,
     IDC_NEW_OFFTHERECORD_WINDOW_TOR},
#if BUILDFLAG(ENABLE_COMMANDER)
    // Open Command with Ctrl+Space
    {ui::VKEY_SPACE, ui::EF_CONTROL_DOWN, IDC_COMMANDER}
#endif
#endif
};

}  // namespace

// Our own version of GetAcceleratorList(). This removes the upstream
// accelerator for new split tab on Windows and Linux, as it conflicts with our
// existing Tor shortcut (see `kBraveAcceleratorMap`) and adds our own
// accelerators.
std::vector<AcceleratorMapping> GetAcceleratorList() {
  std::vector<AcceleratorMapping> accelerator_list(
      GetAcceleratorList_ChromiumImpl());

  // Remove the upstream accelerator for new split tab on Windows and Linux, as
  // it conflicts with our existing Tor shortcut (see `kBraveAcceleratorMap`
  // above)
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
  std::erase_if(accelerator_list, [](const AcceleratorMapping& m) {
    return m.keycode == ui::VKEY_N &&
           m.modifiers == (ui::EF_SHIFT_DOWN | ui::EF_ALT_DOWN) &&
           m.command_id == IDC_NEW_SPLIT_TAB;
  });
#endif

  size_t brave_entries_start = accelerator_list.size();
  base::Extend(accelerator_list, base::span(kBraveAcceleratorMap));

  // GetAcceleratorList_ChromiumImpl() already resolved action_id for its own
  // entries, but it ran before kBraveAcceleratorMap was appended, so our
  // entries need the same resolution here.
  for (size_t i = brave_entries_start; i < accelerator_list.size(); ++i) {
    AcceleratorMapping& mapping = accelerator_list[i];
    mapping.action_id = chrome::GetActionIdForCommandId(mapping.command_id);
  }

  return accelerator_list;
}
