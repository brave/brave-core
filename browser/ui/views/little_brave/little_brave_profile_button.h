/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_LITTLE_BRAVE_LITTLE_BRAVE_PROFILE_BUTTON_H_
#define BRAVE_BROWSER_UI_VIEWS_LITTLE_BRAVE_LITTLE_BRAVE_PROFILE_BUTTON_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "brave/browser/ui/views/profiles/brave_avatar_toolbar_button.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/controls/button/button.h"

class BrowserWindowInterface;

namespace views {
class MenuRunner;
}  // namespace views

namespace little_brave {

// The profile button of a Little Brave window. It looks like the regular
// profile button, but opens a list of profiles to switch the window to, and
// only shows when there is more than one profile to pick from.
class LittleBraveProfileButton : public BraveAvatarToolbarButton,
                                 public ui::SimpleMenuModel::Delegate,
                                 public ProfileAttributesStorage::Observer {
  METADATA_HEADER(LittleBraveProfileButton, BraveAvatarToolbarButton)

 public:
  explicit LittleBraveProfileButton(BrowserWindowInterface* browser);
  LittleBraveProfileButton(const LittleBraveProfileButton&) = delete;
  LittleBraveProfileButton& operator=(const LittleBraveProfileButton&) = delete;
  ~LittleBraveProfileButton() override;

  // AvatarToolbarButton:
  void ButtonPressed(bool is_source_accelerator) override;

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdChecked(int command_id) const override;
  void ExecuteCommand(int command_id, int event_flags) override;

  // ProfileAttributesStorage::Observer:
  void OnProfileAdded(const base::FilePath& profile_path) override;
  void OnProfileWasRemoved(const base::FilePath& profile_path,
                           const std::u16string& profile_name) override;
  void OnProfileIsOmittedChanged(const base::FilePath& profile_path) override;
  void OnProfileSigninRequiredChanged(
      const base::FilePath& profile_path) override;

 private:
  void UpdateVisibility();
  void OnMenuClosed();

  const raw_ptr<BrowserWindowInterface> browser_;
  // The profile of each menu item, by command id.
  std::vector<base::FilePath> profile_menu_paths_;
  std::unique_ptr<ui::SimpleMenuModel> profile_menu_model_;
  std::unique_ptr<views::MenuRunner> profile_menu_runner_;
  std::optional<views::Button::ScopedAnchorHighlight> profile_menu_highlight_;
  base::ScopedObservation<ProfileAttributesStorage,
                          ProfileAttributesStorage::Observer>
      profile_storage_observation_{this};
};

}  // namespace little_brave

#endif  // BRAVE_BROWSER_UI_VIEWS_LITTLE_BRAVE_LITTLE_BRAVE_PROFILE_BUTTON_H_
