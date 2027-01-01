/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/toolbar/brave_bookmark_context_menu_controller.h"

#include <memory>
#include <utility>
#include <vector>

#include "base/check_is_test.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/ui/bookmark/brave_bookmark_prefs.h"
#include "brave/browser/ui/browser_commands.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/bookmarks/bookmark_context_menu_controller.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/grit/generated_resources.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/prefs/pref_service.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/browser/containers/containers_service_factory.h"
#include "brave/components/containers/core/browser/containers_service.h"
#include "brave/components/containers/core/common/features.h"
#endif

BraveBookmarkContextMenuController::BraveBookmarkContextMenuController(
    gfx::NativeWindow parent_window,
    BookmarkContextMenuControllerDelegate* delegate,
    BrowserWindowInterface* browser,
    Profile* profile,
    BookmarkLaunchLocation opened_from,
    const std::vector<
        raw_ptr<const bookmarks::BookmarkNode, DanglingUntriaged>>& selection,
    bool can_paste)
    : BookmarkContextMenuController(parent_window,
                                    delegate,
                                    browser,
                                    profile,
                                    opened_from,
                                    selection,
                                    can_paste),
      browser_(browser),
      prefs_(browser_ ? browser_->GetProfile()->GetPrefs() : nullptr) {
  if (!browser_) {
    CHECK_IS_TEST();
  }
  AddShowAllBookmarksButtonMenu();
#if BUILDFLAG(ENABLE_CONTAINERS)
  if (base::FeatureList::IsEnabled(containers::features::kContainers)) {
    // Get URLs to open: the selected URL bookmark, or the URL bookmarks that
    // are immediate children of the selected folder (same as "Open all", which
    // doesn't recurse).
    std::vector<GURL> urls;
    const bool is_folder = selection.size() == 1u && selection[0]->is_folder();
    if (selection.size() == 1u) {
      if (selection[0]->is_url()) {
        urls.push_back(selection[0]->url());
      } else if (is_folder) {
        for (const auto& child : selection[0]->children()) {
          if (child->is_url()) {
            urls.push_back(child->url());
          }
        }
      }
    }
    MaybeAddContainersBookmarkSubmenu(profile, std::move(urls), is_folder);
  }
#endif
  bookmark_model_ = BookmarkModelFactory::GetForBrowserContext(profile);
}

BraveBookmarkContextMenuController::~BraveBookmarkContextMenuController() =
    default;

#if BUILDFLAG(ENABLE_CONTAINERS)
void BraveBookmarkContextMenuController::MaybeAddContainersBookmarkSubmenu(
    Profile* profile,
    std::vector<GURL> urls,
    bool is_folder) {
  std::erase_if(urls, [](const GURL& url) { return !url.is_valid(); });
  if (urls.empty()) {
    return;
  }
  const int url_count = static_cast<int>(urls.size());

  auto* service = ContainersServiceFactory::GetForProfile(profile);
  if (!service) {
    return;
  }

  if (!service->ShouldShowContainerControls()) {
    return;
  }

  std::optional<size_t> first_separator_index;
  for (size_t i = 0; i < menu_model()->GetItemCount(); ++i) {
    if (menu_model()->GetTypeAt(i) == ui::MenuModel::TYPE_SEPARATOR) {
      first_separator_index = i;
      break;
    }
  }

  containers_bookmark_menu_model_delegate_ =
      std::make_unique<containers::ContainersBookmarkMenuModelDelegate>(
          browser_, std::move(urls));
  containers_bookmark_submenu_ =
      std::make_unique<containers::ContainersMenuModel>(
          *containers_bookmark_menu_model_delegate_, *service);
  containers_bookmark_submenu_label_ =
      is_folder ? l10n_util::GetPluralStringFUTF16(
                      IDS_CXMENU_OPEN_ALL_IN_CONTAINER_COUNT, url_count)
                : l10n_util::GetStringUTF16(IDS_CXMENU_OPEN_IN_CONTAINER);

  if (first_separator_index.has_value()) {
    menu_model()->InsertSubMenuAt(*first_separator_index, IDC_OPEN_IN_CONTAINER,
                                  containers_bookmark_submenu_label_,
                                  containers_bookmark_submenu_.get());
  } else {
    menu_model()->AddSubMenu(IDC_OPEN_IN_CONTAINER,
                             containers_bookmark_submenu_label_,
                             containers_bookmark_submenu_.get());
  }
}
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

bool BraveBookmarkContextMenuController::IsCommandIdChecked(
    int command_id) const {
  if (command_id == IDC_TOGGLE_ALL_BOOKMARKS_BUTTON_VISIBILITY) {
    // Even test sets prefs for testing, there could be timing when prefs_ is
    // nullptr on creation.
    if (!prefs_) {
      CHECK_IS_TEST();
      return false;
    }
    return prefs_->GetBoolean(brave::bookmarks::prefs::kShowAllBookmarksButton);
  }

#if BUILDFLAG(ENABLE_CONTAINERS)
  if (containers_bookmark_submenu_) {
    if (command_id == IDC_OPEN_IN_CONTAINER) {
      return false;
    }
    if (containers_bookmark_submenu_->GetIndexOfCommandId(command_id)) {
      return containers_bookmark_submenu_->IsCommandIdChecked(command_id);
    }
  }
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

  return BookmarkContextMenuController::IsCommandIdChecked(command_id);
}

bool BraveBookmarkContextMenuController::IsCommandIdEnabled(
    int command_id) const {
  if (command_id == IDC_TOGGLE_ALL_BOOKMARKS_BUTTON_VISIBILITY) {
    return true;
  }

#if BUILDFLAG(ENABLE_CONTAINERS)
  if (containers_bookmark_submenu_) {
    if (command_id == IDC_OPEN_IN_CONTAINER) {
      return true;
    }
    if (containers_bookmark_submenu_->GetIndexOfCommandId(command_id)) {
      return containers_bookmark_submenu_->IsCommandIdEnabled(command_id);
    }
  }
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

  return BookmarkContextMenuController::IsCommandIdEnabled(command_id);
}

bool BraveBookmarkContextMenuController::IsCommandIdVisible(
    int command_id) const {
  if (command_id == IDC_TOGGLE_ALL_BOOKMARKS_BUTTON_VISIBILITY) {
    // If the 'Other Bookmarks' node has no children, then hiding the 'Show all
    // bookmarks button' option from drop down as showing the option and the
    // 'All Bookmarks' button serves no purpose.
    // returning false if other bookmark node is empty, else true.
    return !bookmark_model_->other_node()->children().empty();
  }

#if BUILDFLAG(ENABLE_CONTAINERS)
  if (containers_bookmark_submenu_) {
    if (command_id == IDC_OPEN_IN_CONTAINER) {
      return true;
    }
    if (containers_bookmark_submenu_->GetIndexOfCommandId(command_id)) {
      return containers_bookmark_submenu_->IsCommandIdVisible(command_id);
    }
  }
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

  return BookmarkContextMenuController::IsCommandIdVisible(command_id);
}

void BraveBookmarkContextMenuController::ExecuteCommand(int command_id,
                                                        int event_flags) {
  if (command_id == IDC_TOGGLE_ALL_BOOKMARKS_BUTTON_VISIBILITY) {
    if (!browser_) {
      CHECK_IS_TEST();
    }

    brave::ToggleAllBookmarksButtonVisibility(browser_);
    return;
  }

#if BUILDFLAG(ENABLE_CONTAINERS)
  if (containers_bookmark_submenu_) {
    if (containers_bookmark_submenu_->GetIndexOfCommandId(command_id)) {
      containers_bookmark_submenu_->ExecuteCommand(command_id, event_flags);
      return;
    }
  }
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

  BookmarkContextMenuController::ExecuteCommand(command_id, event_flags);
}

std::u16string BraveBookmarkContextMenuController::GetLabelForCommandId(
    int command_id) const {
  if (command_id == IDC_TOGGLE_ALL_BOOKMARKS_BUTTON_VISIBILITY) {
    return l10n_util::GetStringUTF16(IDS_SHOW_ALL_BOOKMARKS_BUTTON);
  }

#if BUILDFLAG(ENABLE_CONTAINERS)
  if (containers_bookmark_submenu_) {
    if (command_id == IDC_OPEN_IN_CONTAINER) {
      return containers_bookmark_submenu_label_;
    }
    if (containers_bookmark_submenu_->GetIndexOfCommandId(command_id)) {
      return containers_bookmark_submenu_->GetLabelForCommandId(command_id);
    }
  }
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

  return BookmarkContextMenuController::GetLabelForCommandId(command_id);
}

#if BUILDFLAG(ENABLE_CONTAINERS)
containers::ContainersMenuModel*
BraveBookmarkContextMenuController::GetContainersBookmarkSubmenuModel() {
  return containers_bookmark_submenu_.get();
}
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

void BraveBookmarkContextMenuController::AddShowAllBookmarksButtonMenu() {
  menu_model()->AddCheckItemWithStringId(
      IDC_TOGGLE_ALL_BOOKMARKS_BUTTON_VISIBILITY,
      IDS_SHOW_ALL_BOOKMARKS_BUTTON);
}

void BraveBookmarkContextMenuController::SetPrefsForTesting(
    PrefService* prefs) {
  prefs_ = prefs;  // IN-TEST
}
