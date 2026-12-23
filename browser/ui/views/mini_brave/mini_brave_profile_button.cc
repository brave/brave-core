/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/mini_brave/mini_brave_profile_button.h"

#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/browser/ui/mini_brave/mini_brave_profile.h"
#include "brave/browser/ui/mini_brave/mini_brave_window.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/menu/menu_runner.h"

namespace mini_brave {

namespace {

constexpr int kMenuAvatarSize = 16;

}  // namespace

MiniBraveProfileButton::MiniBraveProfileButton(BrowserWindowInterface* browser)
    : BraveAvatarToolbarButton(browser), browser_(browser) {
  GetViewAccessibility().SetHasPopup(ax::mojom::HasPopup::kMenu);
  if (ProfileManager* profile_manager = g_browser_process->profile_manager()) {
    profile_storage_observation_.Observe(
        &profile_manager->GetProfileAttributesStorage());
  }
  UpdateVisibility();
}

MiniBraveProfileButton::~MiniBraveProfileButton() = default;

void MiniBraveProfileButton::ButtonPressed(bool is_source_accelerator) {
  if (profile_menu_runner_ && profile_menu_runner_->IsRunning()) {
    return;
  }

  profile_menu_paths_.clear();
  profile_menu_model_ = std::make_unique<ui::SimpleMenuModel>(this);
  for (ProfileAttributesEntry* entry : GetProfilesForMiniBrave()) {
    const int command_id = static_cast<int>(profile_menu_paths_.size());
    profile_menu_paths_.push_back(entry->GetPath());
    profile_menu_model_->AddCheckItem(command_id, entry->GetName());
    profile_menu_model_->SetIcon(
        profile_menu_model_->GetItemCount() - 1,
        ui::ImageModel::FromImage(profiles::GetSizedAvatarIcon(
            entry->GetAvatarIcon(kMenuAvatarSize), kMenuAvatarSize,
            kMenuAvatarSize, profiles::SHAPE_CIRCLE)));
  }

  profile_menu_runner_ = std::make_unique<views::MenuRunner>(
      profile_menu_model_.get(), views::MenuRunner::HAS_MNEMONICS,
      base::BindRepeating(&MiniBraveProfileButton::OnMenuClosed,
                          base::Unretained(this)));
  profile_menu_highlight_ = AddAnchorHighlight();
  profile_menu_runner_->RunMenuAt(
      GetWidget(), /*button_controller=*/nullptr, GetAnchorBoundsInScreen(),
      views::MenuAnchorPosition::kTopRight,
      is_source_accelerator ? ui::mojom::MenuSourceType::kKeyboard
                            : ui::mojom::MenuSourceType::kMouse);
}

bool MiniBraveProfileButton::IsCommandIdChecked(int command_id) const {
  CHECK_LT(static_cast<size_t>(command_id), profile_menu_paths_.size());
  return profile_menu_paths_[command_id] == browser_->GetProfile()->GetPath();
}

void MiniBraveProfileButton::ExecuteCommand(int command_id, int event_flags) {
  CHECK_LT(static_cast<size_t>(command_id), profile_menu_paths_.size());
  // Switching profiles closes this window, so do it once the menu is gone.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<BrowserWindowInterface> browser,
                        const base::FilePath& profile_path) {
                       if (browser) {
                         ReopenInProfile(browser.get(), profile_path);
                       }
                     },
                     browser_->GetWeakPtr(), profile_menu_paths_[command_id]));
}

void MiniBraveProfileButton::OnProfileAdded(
    const base::FilePath& profile_path) {
  UpdateVisibility();
}

void MiniBraveProfileButton::OnProfileWasRemoved(
    const base::FilePath& profile_path,
    const std::u16string& profile_name) {
  UpdateVisibility();
}

void MiniBraveProfileButton::OnProfileIsOmittedChanged(
    const base::FilePath& profile_path) {
  UpdateVisibility();
}

void MiniBraveProfileButton::OnProfileSigninRequiredChanged(
    const base::FilePath& profile_path) {
  UpdateVisibility();
}

void MiniBraveProfileButton::UpdateVisibility() {
  SetVisible(GetProfilesForMiniBrave().size() > 1);
}

void MiniBraveProfileButton::OnMenuClosed() {
  profile_menu_highlight_.reset();
}

BEGIN_METADATA(MiniBraveProfileButton)
END_METADATA

}  // namespace mini_brave
