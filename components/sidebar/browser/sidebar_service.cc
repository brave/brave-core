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
#include "base/check_deref.h"
#include "base/check_is_test.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/utf_string_conversions.h"
#include "base/types/to_address.h"
#include "base/values.h"
#include "brave/components/sidebar/browser/constants.h"
#include "brave/components/sidebar/browser/pref_names.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"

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
// their properties come from the BuiltInItemProvider on load.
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

constexpr char kNoteIdKey[] = "id";
constexpr char kNoteTitleKey[] = "title";
constexpr char kNoteContentKey[] = "content";
constexpr char kNoteTimestampKey[] = "timestamp";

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
  registry->RegisterListPref(kSidebarNotes);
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
    std::unique_ptr<BuiltInItemProvider> built_in_item_provider)
    : prefs_(CHECK_DEREF(prefs)),
      sidebar_p3a_(prefs),
      built_in_item_provider_(std::move(built_in_item_provider)) {
  CHECK(built_in_item_provider_);
  // Some non-sidebar unittest could not register the prefs.
  if (!prefs_->FindPreference(kSidebarShowOption)) {
    CHECK_IS_TEST();
    return;
  }

  LoadSidebarItems();
  LoadNotes();

  pref_change_registrar_.Init(base::to_address(prefs_));
  pref_change_registrar_.Add(
      kSidebarShowOption,
      base::BindRepeating(&SidebarService::OnShowSidebarOptionChanged,
                          base::Unretained(this)));

  // Unretained is safe: the provider is owned by this service, so it cannot
  // outlive the callback's target.
  built_in_item_provider_->SetItemsChangedCallback(
      base::BindRepeating(&SidebarService::OnBuiltInItemAvailabilityChanged,
                          base::Unretained(this)));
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
  const auto available = built_in_item_provider_->GetAvailableItems();

  // Iterate in reverse so removing doesn't invalidate indices.
  for (int i = static_cast<int>(items_.size()) - 1; i >= 0; --i) {
    const auto& item = items_[i];
    if (item.is_built_in_type() &&
        !std::ranges::contains(available, item.built_in_item_type,
                               &SidebarItem::built_in_item_type)) {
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
void SidebarService::LoadNotes() {
  notes_.clear();
  const base::ListValue& list = prefs_->GetList(kSidebarNotes);
  for (const auto& entry : list) {
    const auto* dict = entry.GetIfDict();
    if (!dict) {
      continue;
    }
    const auto* id = dict->FindString(kNoteIdKey);
    if (!id || id->empty()) {
      continue;
    }
    Notes note;
    note.id = *id;
    if (const auto* title = dict->FindString(kNoteTitleKey)) {
      note.title = *title;
    }
    if (const auto* content = dict->FindString(kNoteContentKey)) {
      note.content = *content;
    }
    // base::DictValue doesn't store native int64_t, so timestamps are
    // serialized as double (which safely represents integers up to 2^53).
    if (const auto timestamp = dict->FindDouble(kNoteTimestampKey)) {
      note.timestamp = static_cast<int64_t>(*timestamp);
    }
    notes_.push_back(std::move(note));
  }
}

void SidebarService::UpdateNotesToPrefStore() {
  base::ListValue list;
  for (const auto& note : notes_) {
    base::DictValue dict;
    dict.Set(kNoteIdKey, note.id);
    dict.Set(kNoteTitleKey, note.title);
    dict.Set(kNoteContentKey, note.content);
    dict.Set(kNoteTimestampKey, static_cast<double>(note.timestamp));
    list.Append(std::move(dict));
  }
  prefs_->SetList(kSidebarNotes, std::move(list));
}

void SidebarService::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void SidebarService::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

void SidebarService::AddNote(const Notes& note) {
  notes_.push_back(note);
  for (Observer& obs : observers_) {
    obs.OnNoteAdded(note);
  }
  UpdateNotesToPrefStore();
}

void SidebarService::UpdateNote(const Notes& updated_note) {
  const auto it =
      std::find_if(notes_.begin(), notes_.end(),
                   [&updated_note](const Notes& note) {
                     return note.id == updated_note.id;
                   });
  if (it == notes_.end()) {
    return;
  }

  it->title = updated_note.title;
  it->content = updated_note.content;
  it->timestamp = updated_note.timestamp;
  for (Observer& obs : observers_) {
    obs.OnNoteUpdated(*it);
  }
  UpdateNotesToPrefStore();
}

void SidebarService::DeleteNote(const std::string& id) {
  const size_t erased = std::erase_if(
      notes_, [&id](const Notes& note) { return note.id == id; });
  if (erased > 0) {
    for (Observer& obs : observers_) {
      obs.OnNoteDeleted(id);
    }
    UpdateNotesToPrefStore();
  }
}

const std::vector<Notes>& SidebarService::GetNotes() const {
  return notes_;
}

std::vector<SidebarItem> SidebarService::GetHiddenDefaultSidebarItems() const {
  const auto added_default_items = GetCurrentlyPresentBuiltInTypes();
  auto default_items = built_in_item_provider_->GetAvailableItems();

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

bool SidebarService::IsEditableItemAt(size_t index) const {
  DCHECK(index < items_.size());
  return items_[index].is_web_type();
}

void SidebarService::SetSidebarShowOption(ShowSidebarOption show_options) {
  CHECK(IsValidShowSidebarOption(show_options));
  prefs_->SetInteger(kSidebarShowOption, static_cast<int>(show_options));
}

void SidebarService::LoadSidebarItems() {
  // Built-in items this profile might still be owed, each tagged with where it
  // belongs in the default order. Each step consumes the ones it accounts for;
  // whatever survives has never been shown or hidden.
  auto defaults = built_in_item_provider_->GetAvailableItems();
  std::vector<PendingDefault> pending_defaults;
  pending_defaults.reserve(defaults.size());
  for (size_t i = 0; i < defaults.size(); ++i) {
    pending_defaults.emplace_back(std::move(defaults[i]), i);
  }

  LoadStoredItems(pending_defaults);
  RemoveUserHiddenDefaults(pending_defaults);
  InsertUnseenDefaults(pending_defaults);
}

// static
std::vector<SidebarService::PendingDefault>::iterator
SidebarService::FindPendingDefault(
    std::vector<PendingDefault>& pending_defaults,
    SidebarItem::BuiltInItemType type) {
  return std::ranges::find_if(pending_defaults, [type](const auto& pending) {
    return pending.item.built_in_item_type == type;
  });
}

void SidebarService::LoadStoredItems(
    std::vector<PendingDefault>& pending_defaults) {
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
    auto iter = FindPendingDefault(
        pending_defaults,
        static_cast<SidebarItem::BuiltInItemType>(*built_in_type_value));
    // It might be an item which is no longer offered as built-in.
    if (iter == pending_defaults.end()) {
      VLOG(1) << "item not found: " << stored->DebugString();
      continue;
    }
    items_.push_back(std::move(iter->item));
    pending_defaults.erase(iter);
  }
}

void SidebarService::RemoveUserHiddenDefaults(
    std::vector<PendingDefault>& pending_defaults) {
  const auto* preference = prefs_->FindPreference(kSidebarHiddenBuiltInItems);
  if (preference->IsDefaultValue()) {
    return;
  }

  for (const auto& entry : preference->GetValue()->GetList()) {
    DVLOG(2) << "hide built-in item with id: " << entry.GetInt();
    auto iter = FindPendingDefault(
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
    std::vector<PendingDefault>& pending_defaults) {
  for (auto& pending : pending_defaults) {
    // Add at the default index for the first time. For users which haven't
    // changed any order, or removed items, this will be at the intentional
    // index. For users who have re-ordered, this will be different but still
    // acceptable. It will be a minority of cases where it gets inserted in to
    // the middle of custom items, but that will still work.
    const auto index = std::min(pending.default_index, items_.size());
    VLOG(2) << "Inserting built-in item ("
            << static_cast<int>(pending.item.built_in_item_type)
            << " with default index: " << pending.default_index
            << " at actual index: " << index;
    items_.insert(items_.begin() + index, std::move(pending.item));
  }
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
  const auto defaults = built_in_item_provider_->GetAvailableItems();
  auto iter = FindBuiltInItem(defaults, item.built_in_item_type);
  // Every built-in item reaching AddItem() came from
  // GetHiddenDefaultSidebarItems(), which is derived from this same list.
  CHECK(iter != defaults.end());

  while (iter != std::begin(defaults)) {
    --iter;
    auto pos = FindBuiltInItem(items, iter->built_in_item_type);
    if (pos != items.end()) {
      return std::distance(items.begin(), pos) + 1;
    }
  }

  // No preceding default is present, so this is the first built-in item.
  return 0;
}

}  // namespace sidebar
