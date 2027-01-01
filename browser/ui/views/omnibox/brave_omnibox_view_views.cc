/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/omnibox/brave_omnibox_view_views.h"

#include <optional>
#include <utility>

#include "base/functional/callback.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/brave_browser_features.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/browser/ui/omnibox/clean_link_utils.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/omnibox/clipboard_utils.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/omnibox/omnibox_edit_model.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/grit/generated_resources.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/omnibox_client.h"
#include "components/search_engines/template_url_service.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/gfx/text_elider.h"

namespace {
void BraveUpdateContextMenu(ui::SimpleMenuModel* menu_contents, GURL url) {
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  std::optional<size_t> copy_position = menu_contents->GetIndexOfCommandId(
      std::to_underlying(ui::TouchEditable::MenuCommands::kCopy));
  if (!copy_position) {
    return;
  }
  menu_contents->InsertItemWithStringIdAt(
      copy_position.value() + 1, IDC_COPY_CLEAN_LINK, IDS_COPY_CLEAN_LINK);
}
}  // namespace

BraveOmniboxViewViews::BraveOmniboxViewViews(bool popup_window_mode,
                                             OmniboxController* controller,
                                             LocationBarView* location_bar_view,
                                             const gfx::FontList& font_list)
    : OmniboxViewViews(popup_window_mode,
                       controller,
                       location_bar_view,
                       font_list) {}

BraveOmniboxViewViews::~BraveOmniboxViewViews() = default;

std::optional<GURL> BraveOmniboxViewViews::GetURLToCopy() {
  return brave::GetSelectedURLForCleanLink(*this, *controller()->edit_model());
}

bool BraveOmniboxViewViews::SelectedTextIsURL() {
  return GetURLToCopy().has_value();
}

void BraveOmniboxViewViews::CopySanitizedURL(const GURL& url) {
  OnBeforePossibleChange();
  brave::CopySanitizedURL(GetLastActiveBrowserWindowInterfaceWithAnyProfile(),
                          url);
  OnAfterPossibleChange(true);
}

#if BUILDFLAG(IS_WIN)
bool BraveOmniboxViewViews::AcceleratorPressed(
    const ui::Accelerator& accelerator) {
  if (!base::FeatureList::IsEnabled(features::kBraveCopyCleanLinkByDefault)) {
    return OmniboxViewViews::AcceleratorPressed(accelerator);
  }

  ui::KeyEvent event(
      accelerator.key_state() == ui::Accelerator::KeyState::PRESSED
          ? ui::EventType::kKeyPressed
          : ui::EventType::kKeyReleased,
      accelerator.key_code(), accelerator.modifiers());
  auto command = GetCommandForKeyEvent(event);
  auto url_to_copy = GetURLToCopy();
  if ((GetTextInputType() != ui::TEXT_INPUT_TYPE_PASSWORD) &&
      (command != ui::TextEditCommand::COPY)) {
    return OmniboxViewViews::AcceleratorPressed(accelerator);
  }
  if (!url_to_copy.has_value()) {
    return OmniboxViewViews::AcceleratorPressed(accelerator);
  }
  CopySanitizedURL(url_to_copy.value());
  return true;
}
#endif  // BUILDFLAG(IS_WIN)

bool BraveOmniboxViewViews::GetAcceleratorForCommandId(
    int command_id,
    ui::Accelerator* accelerator) const {
  if (base::FeatureList::IsEnabled(features::kBraveCopyCleanLinkByDefault)) {
    bool is_url = const_cast<BraveOmniboxViewViews*>(this)->SelectedTextIsURL();
    if (is_url) {
      if (command_id ==
          std::to_underlying(ui::TouchEditable::MenuCommands::kCopy)) {
        return false;
      }
      if (command_id == IDC_COPY_CLEAN_LINK) {
        *accelerator = ui::Accelerator(ui::VKEY_C, ui::EF_PLATFORM_ACCELERATOR);
        return true;
      }
    }
  }
  return OmniboxViewViews::GetAcceleratorForCommandId(command_id, accelerator);
}

#if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_MAC)
void BraveOmniboxViewViews::ExecuteTextEditCommand(
    ui::TextEditCommand command) {
  if (base::FeatureList::IsEnabled(features::kBraveCopyCleanLinkByDefault)) {
    auto url_to_copy = GetURLToCopy();
    if (command == ui::TextEditCommand::COPY && url_to_copy.has_value()) {
      CopySanitizedURL(url_to_copy.value());
      return;
    }
  }
  OmniboxViewViews::ExecuteTextEditCommand(command);
}
#endif  // BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_MAC)

void BraveOmniboxViewViews::ExecuteCommand(int command_id, int event_flags) {
  // Context-menu "Copy Clean Link" must use the omnibox selection, not the
  // tab's visible URL (BraveBrowserCommandController falls back to that).
  if (command_id == IDC_COPY_CLEAN_LINK) {
    auto url_to_copy = GetURLToCopy();
    if (url_to_copy.has_value()) {
      CopySanitizedURL(url_to_copy.value());
      return;
    }
  }

  // Do paste and search here instead of delegating to
  // OmniboxEditModel::PasteAndGo(). In OmniboxEditModel, only normal
  // profile's search provider is used because same AutocompleteClassifier is
  // shared between normal and private profile.
  // Also, early return if |location_bar_view_| is null as it would be needed to
  // get Browser instance pointer. It could be null in unit test.
  if (command_id != IDC_PASTE_AND_GO || !location_bar_view_) {
    return OmniboxViewViews::ExecuteCommand(command_id, event_flags);
  }

  GetClipboardTextForPasteAndSearch(base::BindOnce(
      &BraveOmniboxViewViews::OnClipboardTextForPasteAndSearchRetrieved,
      weak_factory_.GetWeakPtr(), command_id, event_flags));
}

void BraveOmniboxViewViews::OnClipboardTextForPasteAndSearchRetrieved(
    int command_id,
    int event_flags,
    std::u16string clipboard_text) {
  DCHECK(location_bar_view_);

  if (clipboard_text.empty()) {
    OmniboxViewViews::ExecuteCommand(command_id, event_flags);
    return;
  }

  constexpr size_t kMaxSelectionTextLength = 50;
  std::u16string selection_text = gfx::TruncateString(
      clipboard_text, kMaxSelectionTextLength, gfx::WORD_BREAK);

  const auto* service = controller()->client()->GetTemplateURLService();
  const auto url =
      service->GenerateSearchURLForDefaultSearchProvider(selection_text);
  if (!url.is_valid()) {
    OmniboxViewViews::ExecuteCommand(command_id, event_flags);
    return;
  }

  NavigateParams params(location_bar_view_->browser(), url,
                        ui::PAGE_TRANSITION_GENERATED);
  params.disposition = ui::mojom::WindowOpenDisposition::kCurrentTab;
  Navigate(&params);
}

void BraveOmniboxViewViews::GetClipboardTextForPasteAndSearch(
    base::OnceCallback<void(std::u16string)> callback) {
  if (ui::Clipboard::GetForCurrentThread()
          ->IsMarkedByOriginatorAsConfidential()) {
    std::move(callback).Run(std::u16string());
    return;
  }

  GetClipboardText(
      /*notify_if_restricted=*/false,
      base::BindOnce(
          [](base::WeakPtr<BraveOmniboxViewViews> self,
             base::OnceCallback<void(std::u16string)> callback,
             std::u16string clipboard_text) {
            if (self) {
              if (!clipboard_text.empty()) {
                AutocompleteMatch match;
                self->controller()->edit_model()->ClassifyString(
                    clipboard_text, &match, nullptr);
                if (!AutocompleteMatch::IsSearchType(match.type)) {
                  clipboard_text = std::u16string();
                }
              }
              std::move(callback).Run(std::move(clipboard_text));
            }
          },
          weak_factory_.GetWeakPtr(), std::move(callback)));
}

void BraveOmniboxViewViews::UpdateContextMenu(
    ui::SimpleMenuModel* menu_contents) {
  OmniboxViewViews::UpdateContextMenu(menu_contents);
  auto url_to_copy = GetURLToCopy();
  if (url_to_copy.has_value()) {
    BraveUpdateContextMenu(menu_contents, url_to_copy.value());
  }
}

BEGIN_METADATA(BraveOmniboxViewViews)
END_METADATA
