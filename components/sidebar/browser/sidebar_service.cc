/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/sidebar/browser/sidebar_service.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_is_test.h"
#include "base/check_op.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/notreached.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/sidebar/browser/constants.h"
#include "brave/components/sidebar/browser/pref_names.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "components/grit/brave_components_strings.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "ui/base/l10n/l10n_util.h"

#if BUILDFLAG(ENABLE_BRAVE_TALK)
#include "brave/components/brave_talk/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

#if BUILDFLAG(ENABLE_PLAYLIST)
#include "brave/components/playlist/core/browser/utils.h"
#include "brave/components/playlist/core/common/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
#include "brave/components/brave_news/common/features.h"
#include "brave/components/brave_news/common/pref_names.h"
#endif

namespace sidebar {

namespace {

// Whether `option` is one this version still offers. Retired values are
// reachable by casting whatever the pref happens to hold, so this can't be a
// NOTREACHED()-terminated exhaustive switch.
bool IsValidShowSidebarOption(SidebarService::ShowSidebarOption option) {
  switch (option) {
    case SidebarService::ShowSidebarOption::kShowAlways:
    case SidebarService::ShowSidebarOption::kShowOnMouseOver:
    case SidebarService::ShowSidebarOption::kShowNever:
      return true;
  }
  return false;
}

// Locates the built-in item of `type`. Returns an end iterator if absent.
template <typename Range>
auto FindBuiltInItem(Range& items, SidebarItem::BuiltInItemType type) {
  return std::ranges::find(items, type, &SidebarItem::built_in_item_type);
}

// Serializes `item` for the kSidebarItems pref. Built-in items are stored only
// to preserve their order, so they need nothing but their type - the rest of
// their properties come from MakeBuiltInItem() on load.
base::DictValue SerializeItem(const SidebarItem& item) {
  base::DictValue dict;
  dict.Set(kSidebarItemTypeKey, static_cast<int>(item.type));
  dict.Set(kSidebarItemBuiltInItemTypeKey,
           static_cast<int>(item.built_in_item_type));
  if (item.type != SidebarItem::Type::kTypeBuiltIn) {
    dict.Set(kSidebarItemURLKey, item.url.spec());
    dict.Set(kSidebarItemTitleKey, base::UTF16ToUTF8(item.title));
    // Store the declared type, not the effective one, so the choice survives
    // a kSidebarWebPanel toggle.
    dict.Set(kSidebarItemWebPanelKey,
             item.panel_type == SidebarItem::PanelType::kWebPanel);
    dict.Set(kSidebarItemUseMobileUserAgentKey, item.use_mobile_user_agent);
  }
  return dict;
}

// Reads a custom (web) item back from the kSidebarItems pref. Returns
// std::nullopt if the entry has no url, which is the one field such an item
// cannot do without.
std::optional<SidebarItem> DeserializeWebItem(const base::DictValue& dict) {
  const auto url = dict.FindStr(kSidebarItemURLKey);
  if (!url) {
    return std::nullopt;
  }

  const auto title16 = base::UTF8ToUTF16(
      dict.FindStr(kSidebarItemTitleKey).value_or(std::string_view()));
  auto item = dict.FindBool(kSidebarItemWebPanelKey).value_or(false)
                  ? SidebarItem::CreateWebPanelItem(GURL(*url), title16)
                  : SidebarItem::CreateWebTabItem(GURL(*url), title16);
  item.use_mobile_user_agent =
      dict.FindBool(kSidebarItemUseMobileUserAgentKey).value_or(false);
  return item;
}

}  // namespace

bool SidebarItemUpdate::operator==(const SidebarItemUpdate& update) const {
  return index == update.index && title_updated == update.title_updated &&
         url_updated == update.url_updated &&
         panel_type_updated == update.panel_type_updated &&
         use_mobile_user_agent_updated == update.use_mobile_user_agent_updated;
}

// static
void SidebarService::RegisterProfilePrefs(
    PrefRegistrySimple* registry,
    ShowSidebarOption default_show_option) {
  registry->RegisterListPref(kSidebarItems);
  registry->RegisterListPref(kSidebarHiddenBuiltInItems);
  registry->RegisterBooleanPref(kLeoPanelOneShotOpen, false);
  registry->RegisterIntegerPref(kSidebarShowOption,
                                static_cast<int>(default_show_option));
  registry->RegisterIntegerPref(kSidebarItemAddedFeedbackBubbleShowCount, 0);
  registry->RegisterIntegerPref(
      kLastUsedBuiltInItemType,
      static_cast<int>(SidebarItem::BuiltInItemType::kNone));
  registry->RegisterBooleanPref(kSidebarSettingChangeInitialP3AReport, false);
}

SidebarService::SidebarService(
    PrefService* prefs,
    const std::vector<SidebarItem::BuiltInItemType>& default_builtin_items)
    : prefs_(prefs),
      sidebar_p3a_(prefs),
      default_builtin_items_(default_builtin_items) {
  DCHECK(prefs_);
  // Some non-sidebar unittest could not register the prefs.
  if (!prefs_->FindPreference(kSidebarShowOption)) {
    CHECK_IS_TEST();
    return;
  }

  LoadSidebarItems();

  pref_change_registrar_.Init(prefs_);
  pref_change_registrar_.Add(
      kSidebarShowOption,
      base::BindRepeating(&SidebarService::OnShowSidebarOptionChanged,
                          base::Unretained(this)));

  // Watch for pref changes that affect built-in item visibility.
#if BUILDFLAG(ENABLE_AI_CHAT) || BUILDFLAG(ENABLE_BRAVE_TALK) ||    \
    BUILDFLAG(ENABLE_BRAVE_WALLET) || BUILDFLAG(ENABLE_PLAYLIST) || \
    BUILDFLAG(ENABLE_BRAVE_NEWS)
  auto cb =
      base::BindRepeating(&SidebarService::OnBuiltInItemAvailabilityChanged,
                          base::Unretained(this));
#endif
#if BUILDFLAG(ENABLE_AI_CHAT)
  pref_change_registrar_.Add(ai_chat::prefs::kEnabledByPolicy, cb);
#endif
#if BUILDFLAG(ENABLE_BRAVE_TALK)
  pref_change_registrar_.Add(brave_talk::prefs::kDisabledByPolicy, cb);
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  pref_change_registrar_.Add(brave_wallet::kBraveWalletDisabledByPolicy, cb);
#endif
#if BUILDFLAG(ENABLE_PLAYLIST)
  pref_change_registrar_.Add(playlist::kPlaylistEnabledPref, cb);
#endif
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
  // Show/hide the Brave News item as the user opts in or out.
  pref_change_registrar_.Add(brave_news::prefs::kBraveNewsOptedIn, cb);
#endif
}

SidebarService::~SidebarService() = default;

void SidebarService::AddItem(const SidebarItem& item) {
  DCHECK(item.IsValidItem());
  const size_t index = item.is_web_type()
                           ? items_.size()
                           : GetBuiltInItemIndexToInsert(items(), item);
  items_.insert(items_.begin() + index, item);
  observers_.Notify(&Observer::OnItemAdded, item, index);

  UpdateSidebarItemsToPrefStore();
}

void SidebarService::RefreshBuiltInItems() {
  // Iterate in reverse so removing doesn't invalidate indices.
  for (int i = static_cast<int>(items_.size()) - 1; i >= 0; --i) {
    const auto& item = items_[i];
    if (item.is_built_in_type() &&
        !IsBuiltInItemAvailable(item.built_in_item_type)) {
      RemoveItemAt(i);
    }
  }
}

void SidebarService::RemoveItemAt(int index) {
  const SidebarItem removed_item = items_[index];

  observers_.Notify(&Observer::OnWillRemoveItem, removed_item, index);

  items_.erase(items_.begin() + index);
  observers_.Notify(&Observer::OnItemRemoved, removed_item, index);

  UpdateSidebarItemsToPrefStore();
}

void SidebarService::MoveItem(size_t from, size_t to) {
  DCHECK(items_.size() > static_cast<size_t>(from) &&
         items_.size() > static_cast<size_t>(to));

  if (from == to) {
    return;
  }

  const SidebarItem item = items_[from];
  items_.erase(items_.begin() + from);
  items_.insert(items_.begin() + to, item);

  observers_.Notify(&Observer::OnItemMoved, item, from, to);

  UpdateSidebarItemsToPrefStore();
}

void SidebarService::UpdateItem(const SidebarItem& old_item,
                                const SidebarItem& new_item) {
  DCHECK(old_item.url.is_valid() && new_item.url.is_valid());
  DCHECK(!old_item.title.empty() && !new_item.title.empty());

  if (old_item == new_item) {
    return;
  }

  const bool url_updated = old_item.url != new_item.url;
  const bool title_updated = old_item.title != new_item.title;
  const bool panel_type_updated = old_item.panel_type != new_item.panel_type;
  const bool use_mobile_user_agent_updated =
      old_item.use_mobile_user_agent != new_item.use_mobile_user_agent;

  // Sidebar can't have two items with the same url, so reject the update if
  // the new url collides with a different, existing item.
  if (url_updated &&
      std::ranges::contains(items_, new_item.url, &SidebarItem::url)) {
    return;
  }

  auto item_iter = std::ranges::find(items_, old_item.url, &SidebarItem::url);
  if (item_iter == items_.end()) {
    return;
  }

  const size_t index = std::distance(items_.begin(), item_iter);
  DCHECK(IsEditableItemAt(index));
  item_iter->url = new_item.url;
  item_iter->title = new_item.title;
  item_iter->panel_type = new_item.panel_type;
  item_iter->use_mobile_user_agent = new_item.use_mobile_user_agent;

  observers_.Notify(
      &Observer::OnItemUpdated, *item_iter,
      SidebarItemUpdate(index, title_updated, url_updated, panel_type_updated,
                        use_mobile_user_agent_updated));
  UpdateSidebarItemsToPrefStore();
}

void SidebarService::UpdateSidebarItemsToPrefStore() {
  // Every item gets an entry in kSidebarItems, built-in ones included, so that
  // the user's ordering is preserved. kSidebarHiddenBuiltInItems separately
  // records which built-in items were hidden, which is how we tell a built-in
  // item the user has rejected from one they've never been offered.
  base::ListValue items;
  DVLOG(2) << "Serializing items (count: " << items_.size() << ")";
  for (const auto& item : items_) {
    DVLOG(2) << "Adding item to pref list: "
             << static_cast<int>(item.built_in_item_type);
    items.Append(SerializeItem(item));
  }
  prefs_->SetList(kSidebarItems, std::move(items));

  // TODO(petemill): If we make any hidden-by-default built-in items,
  // then this logic needs to change to only consider shown-by-default items,
  // and perhaps use a dict for each item to store whether built-in item is
  // chosen to be added or removed.
  base::ListValue builtin_items;
  for (const auto& hidden_item : GetHiddenDefaultSidebarItems()) {
    builtin_items.Append(static_cast<int>(hidden_item.built_in_item_type));
  }
  prefs_->SetList(kSidebarHiddenBuiltInItems, std::move(builtin_items));
}

void SidebarService::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void SidebarService::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

std::vector<SidebarItem> SidebarService::GetHiddenDefaultSidebarItems() const {
  const auto added_default_items = GetCurrentlyPresentBuiltInTypes();
  auto default_items = GetDefaultSidebarItems();

  auto to_remove =
      std::ranges::remove_if(default_items, [&added_default_items](auto& item) {
        return std::ranges::contains(added_default_items,
                                     item.built_in_item_type);
      });
  default_items.erase(to_remove.begin(), to_remove.end());
  return default_items;
}

std::vector<SidebarItem::BuiltInItemType>
SidebarService::GetCurrentlyPresentBuiltInTypes() const {
  std::vector<SidebarItem::BuiltInItemType> items;
  std::ranges::for_each(items_, [&items](const auto& item) {
    if (item.is_built_in_type()) {
      items.push_back(item.built_in_item_type);
    }
  });
  return items;
}

SidebarService::ShowSidebarOption SidebarService::GetSidebarShowOption() const {
  const auto option =
      static_cast<ShowSidebarOption>(prefs_->GetInteger(kSidebarShowOption));
  if (IsValidShowSidebarOption(option)) {
    return option;
  }

  // A retired option (or junk) is still stored. Fall back to the default this
  // profile registered, which depends on channel and branding.
  return static_cast<ShowSidebarOption>(
      prefs_->GetDefaultPrefValue(kSidebarShowOption)->GetInt());
}

std::optional<SidebarItem> SidebarService::GetDefaultPanelItem() const {
  // A list of preferred item types
  // Use this order for picking active panel when panel is opened as
  // we don't cache previous active panel.
  constexpr SidebarItem::BuiltInItemType kPreferredPanelOrder[] = {
#if BUILDFLAG(ENABLE_AI_CHAT)
      SidebarItem::BuiltInItemType::kChatUI,
#endif
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
      SidebarItem::BuiltInItemType::kBraveNews,
#endif
      SidebarItem::BuiltInItemType::kReadingList,
      SidebarItem::BuiltInItemType::kBookmarks,
#if BUILDFLAG(ENABLE_PLAYLIST)
      SidebarItem::BuiltInItemType::kPlaylist,
#endif
  };

  for (const auto& type : kPreferredPanelOrder) {
    auto found_item_iter = FindBuiltInItem(items_, type);
    if (found_item_iter != items_.end()) {
      DCHECK(found_item_iter->is_side_panel_type());
      return *found_item_iter;
    }
  }
  return std::nullopt;
}

bool SidebarService::IsEditableItemAt(size_t index) const {
  DCHECK(index < items_.size());
  return items_[index].is_web_type();
}

size_t SidebarService::GetDefaultSidebarItemsCountForTesting() const {
  return GetDefaultSidebarItems().size();
}

void SidebarService::SetSidebarShowOption(ShowSidebarOption show_options) {
  CHECK(IsValidShowSidebarOption(show_options));
  prefs_->SetInteger(kSidebarShowOption, static_cast<int>(show_options));
}

void SidebarService::LoadSidebarItems() {
  // Built-in items this profile might still be owed. Each step consumes the
  // ones it accounts for; whatever survives has never been shown or hidden.
  auto pending_defaults = GetDefaultSidebarItems();

  LoadStoredItems(pending_defaults);
  RemoveUserHiddenDefaults(pending_defaults);
  InsertUnseenDefaults(pending_defaults);
}

void SidebarService::LoadStoredItems(
    std::vector<SidebarItem>& pending_defaults) {
  // Holds custom items, plus a placeholder per built-in item for the ordering.
  const auto* preference = prefs_->FindPreference(kSidebarItems);
  if (preference->IsDefaultValue()) {
    return;
  }

  for (const auto& entry : preference->GetValue()->GetList()) {
    const auto* stored = entry.GetIfDict();
    if (!stored) {
      VLOG(1) << "Item in prefs was not a dict: " << entry.DebugString();
      continue;
    }
    DVLOG(2) << "load: " << stored->DebugString();

    const auto type_value = stored->FindInt(kSidebarItemTypeKey);
    if (!type_value) {
      VLOG(1) << "Item has no type: " << stored->DebugString();
      continue;
    }

    if (static_cast<SidebarItem::Type>(*type_value) !=
        SidebarItem::Type::kTypeBuiltIn) {
      if (auto item = DeserializeWebItem(*stored)) {
        items_.push_back(*std::move(item));
      }
      continue;
    }

    // Always use the latest properties for a built-in item, so take it from
    // the pending defaults rather than from what was stored.
    const auto built_in_type_value =
        stored->FindInt(kSidebarItemBuiltInItemTypeKey);
    if (!built_in_type_value) {
      VLOG(1) << "built-in item did not have a type: " << stored->DebugString();
      continue;
    }
    auto iter = FindBuiltInItem(
        pending_defaults,
        static_cast<SidebarItem::BuiltInItemType>(*built_in_type_value));
    // It might be an item which is no longer offered as built-in.
    if (iter == pending_defaults.end()) {
      VLOG(1) << "item not found: " << stored->DebugString();
      continue;
    }
    items_.push_back(std::move(*iter));
    pending_defaults.erase(iter);
  }
}

void SidebarService::RemoveUserHiddenDefaults(
    std::vector<SidebarItem>& pending_defaults) {
  const auto* preference = prefs_->FindPreference(kSidebarHiddenBuiltInItems);
  if (preference->IsDefaultValue()) {
    return;
  }

  for (const auto& entry : preference->GetValue()->GetList()) {
    DVLOG(2) << "hide built-in item with id: " << entry.GetInt();
    auto iter = FindBuiltInItem(
        pending_defaults,
        static_cast<SidebarItem::BuiltInItemType>(entry.GetInt()));
    if (iter == pending_defaults.end()) {
      DLOG(ERROR) << "Asked to hide an item that was already asked to show. "
                     "This indicates something is wrong with the "
                     "serialization process. Id was: "
                  << entry.GetInt();
      continue;
    }
    pending_defaults.erase(iter);
  }
}

void SidebarService::InsertUnseenDefaults(
    std::vector<SidebarItem>& pending_defaults) {
  for (auto& item : pending_defaults) {
    const auto default_index = std::distance(
        std::begin(default_builtin_items_),
        std::ranges::find(default_builtin_items_, item.built_in_item_type));
    // Add at the default index for the first time. For users which haven't
    // changed any order, or removed items, this will be at the intentional
    // index. For users who have re-ordered, this will be different but still
    // acceptable. It will be a minority of cases where it gets inserted in to
    // the middle of custom items, but that will still work.
    const auto index =
        std::min(static_cast<size_t>(default_index), items_.size());
    VLOG(2) << "Inserting built-in item ("
            << static_cast<int>(item.built_in_item_type)
            << " with default index: " << default_index
            << " at actual index: " << index;
    items_.insert(items_.begin() + index, std::move(item));
  }
}

std::vector<SidebarItem> SidebarService::GetDefaultSidebarItems() const {
  std::vector<SidebarItem> items;
  for (const auto& item_type : default_builtin_items_) {
    if (auto item = GetBuiltInItemForType(item_type)) {
      items.push_back(*std::move(item));
    }
  }
  return items;
}

std::optional<SidebarItem> SidebarService::GetBuiltInItemForType(
    SidebarItem::BuiltInItemType type) const {
  if (!IsBuiltInItemAvailable(type)) {
    return std::nullopt;
  }
  return MakeBuiltInItem(type);
}

bool SidebarService::IsBuiltInItemAvailable(
    SidebarItem::BuiltInItemType type) const {
  switch (type) {
#if BUILDFLAG(ENABLE_BRAVE_TALK)
    case SidebarItem::BuiltInItemType::kBraveTalk:
      return !prefs_->GetBoolean(brave_talk::prefs::kDisabledByPolicy);
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    case SidebarItem::BuiltInItemType::kWallet:
      return brave_wallet::IsAllowed(prefs_);
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)
#if BUILDFLAG(ENABLE_PLAYLIST)
    case SidebarItem::BuiltInItemType::kPlaylist:
      return playlist::IsPlaylistAllowed(prefs_);
#endif  // BUILDFLAG(ENABLE_PLAYLIST)
#if BUILDFLAG(ENABLE_AI_CHAT)
    case SidebarItem::BuiltInItemType::kChatUI:
      return ai_chat::IsAIChatEnabled(prefs_);
#endif  // BUILDFLAG(ENABLE_AI_CHAT)
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
    case SidebarItem::BuiltInItemType::kBraveNews:
      // Only offer the Brave News item once the user has opted in, mirroring
      // the toolbar Brave News button which is also gated on this pref.
      return base::FeatureList::IsEnabled(
                 brave_news::features::kBraveNewsSidebar) &&
             prefs_->GetBoolean(brave_news::prefs::kBraveNewsOptedIn);
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)
    case SidebarItem::BuiltInItemType::kBookmarks:
    case SidebarItem::BuiltInItemType::kReadingList:
      return true;
    case SidebarItem::BuiltInItemType::kNone:
      return false;
  }
  NOTREACHED();
}

SidebarItem SidebarService::MakeBuiltInItem(
    SidebarItem::BuiltInItemType type) const {
  switch (type) {
#if BUILDFLAG(ENABLE_BRAVE_TALK)
    case SidebarItem::BuiltInItemType::kBraveTalk:
      return SidebarItem::CreateBuiltInItem(
          type, l10n_util::GetStringUTF16(IDS_SIDEBAR_BRAVE_TALK_ITEM_TITLE),
          SidebarItem::PanelType::kWebPanel, GURL(kBraveTalkURL));
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    case SidebarItem::BuiltInItemType::kWallet:
      // Keep the wallet page URL so IsURLAlreadyAddedToSidebar() /
      // HiddenDefaultSidebarItemsContains() match brave://wallet and the
      // + bubble does not offer a duplicate web-type shortcut.
      return SidebarItem::CreateBuiltInItem(
          type, l10n_util::GetStringUTF16(IDS_SIDEBAR_WALLET_ITEM_TITLE),
          base::FeatureList::IsEnabled(
              brave_wallet::features::kBraveWalletSidePanel)
              ? SidebarItem::PanelType::kSidePanel
              : SidebarItem::PanelType::kNone,
          GURL(kBraveUIWalletPageURL));
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)
#if BUILDFLAG(ENABLE_PLAYLIST)
    case SidebarItem::BuiltInItemType::kPlaylist:
      return SidebarItem::CreateBuiltInItem(
          type, l10n_util::GetStringUTF16(IDS_SIDEBAR_PLAYLIST_ITEM_TITLE),
          SidebarItem::PanelType::kSidePanel, GURL(kPlaylistURL));
#endif  // BUILDFLAG(ENABLE_PLAYLIST)
#if BUILDFLAG(ENABLE_AI_CHAT)
    case SidebarItem::BuiltInItemType::kChatUI:
      return SidebarItem::CreateBuiltInItem(
          type, l10n_util::GetStringUTF16(IDS_CHAT_UI_TITLE),
          SidebarItem::PanelType::kSidePanel);
#endif  // BUILDFLAG(ENABLE_AI_CHAT)
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
    case SidebarItem::BuiltInItemType::kBraveNews:
      return SidebarItem::CreateBuiltInItem(
          type, l10n_util::GetStringUTF16(IDS_BRAVE_NEWS_TITLE),
          SidebarItem::PanelType::kSidePanel, GURL(kBraveNewsURL));
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)
    case SidebarItem::BuiltInItemType::kBookmarks:
      return SidebarItem::CreateBuiltInItem(
          type, l10n_util::GetStringUTF16(IDS_SIDEBAR_BOOKMARKS_ITEM_TITLE),
          SidebarItem::PanelType::kSidePanel);
    case SidebarItem::BuiltInItemType::kReadingList:
      return SidebarItem::CreateBuiltInItem(
          type,
          // TODO(petemill): Have these items created under brave/browser
          // so that we can access common strings, like IDS_READ_LATER_TITLE.
          l10n_util::GetStringUTF16(IDS_SIDEBAR_READING_LIST_ITEM_TITLE),
          SidebarItem::PanelType::kSidePanel);
    case SidebarItem::BuiltInItemType::kNone:
      break;
  }
  NOTREACHED();
}

void SidebarService::OnBuiltInItemAvailabilityChanged() {
  RefreshBuiltInItems();
}

void SidebarService::OnShowSidebarOptionChanged() {
  observers_.Notify(&Observer::OnShowSidebarOptionChanged,
                    GetSidebarShowOption());
}

void SidebarService::AddItemAtForTesting(const SidebarItem& item,
                                         size_t index) {
  // Assume that |index| is valid now in test.
  CHECK_IS_TEST();

  items_.insert(items_.begin() + index, item);
  observers_.Notify(&Observer::OnItemAdded, item, index);

  UpdateSidebarItemsToPrefStore();
}

size_t SidebarService::GetBuiltInItemIndexToInsert(
    const std::vector<SidebarItem>& items,
    const SidebarItem& item) const {
  // Built-in items keep their default relative order, so insert just after the
  // nearest preceding default that is currently present.
  auto iter =
      std::ranges::find(default_builtin_items_, item.built_in_item_type);
  CHECK(iter != default_builtin_items_.end());

  while (iter != std::begin(default_builtin_items_)) {
    --iter;
    auto pos = FindBuiltInItem(items, *iter);
    if (pos != items.end()) {
      return std::distance(items.begin(), pos) + 1;
    }
  }

  // No preceding default is present, so this is the first built-in item.
  return 0;
}

}  // namespace sidebar
