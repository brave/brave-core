/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_SIDEBAR_BROWSER_SIDEBAR_SERVICE_H_
#define BRAVE_COMPONENTS_SIDEBAR_BROWSER_SIDEBAR_SERVICE_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/gtest_prod_util.h"
#include "base/memory/raw_ref.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "brave/components/sidebar/browser/built_in_item_provider.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "brave/components/sidebar/browser/sidebar_p3a.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_change_registrar.h"

class PrefRegistrySimple;
class PrefService;

namespace sidebar {

struct Notes {
  std::string title;
  std::string content;
  std::string id;
  int64_t timestamp = 0;
};

struct SidebarItemUpdate {
  size_t index = 0;
  bool title_updated = false;
  bool url_updated = false;
  bool panel_type_updated = false;
  bool use_mobile_user_agent_updated = false;

  bool operator==(const SidebarItemUpdate& update) const;
};

// Manages a profile's persisted, ordered sidebar items list: loading it from
// and writing it back to prefs, add/remove/move/update, and notifying
// observers. It knows nothing about the features its built-in items point at -
// which of them exist, how they are presented and whether each is permitted
// right now all come from BuiltInItemProvider, implemented in the browser
// layer.
//
// Adding a built-in item therefore needs no change here. Give it an id in
// SidebarItem::BuiltInItemType, then add a row to kBuiltInItems in
// //brave/browser/ui/sidebar/built_in_item_catalog.cc - that one row carries
// its title, icon, url, panel behaviour and availability. Everything this class
// does - ordering, persistence, hiding, insertion at its default position on
// upgrade, removal once it stops being available - then applies to the new item
// as it does to every other built-in one.
class SidebarService : public KeyedService {
 public:
  // Persisted as an int in the kSidebarShowOption pref. A new option can be
  // added with the next unused value, but never renumber or reuse an existing
  // one - a profile may still have the old value stored. 2 is retired (a
  // deprecated show-on-click option).
  enum class ShowSidebarOption {
    kShowAlways = 0,
    kShowOnMouseOver = 1,
    kShowNever = 3,
  };

  class Observer : public base::CheckedObserver {
   public:
    virtual void OnItemAdded(const SidebarItem& item, size_t index) {}
    virtual void OnItemMoved(const SidebarItem& item, size_t from, size_t to) {}
    virtual void OnWillRemoveItem(const SidebarItem& item, size_t index) {}
    virtual void OnItemRemoved(const SidebarItem& item, size_t index) {}
    virtual void OnItemUpdated(const SidebarItem& item,
                               const SidebarItemUpdate& update) {}
    virtual void OnShowSidebarOptionChanged(ShowSidebarOption option) {}
    virtual void OnNoteAdded(const Notes& note) {}
    virtual void OnNoteUpdated(const Notes& note) {}
    virtual void OnNoteDeleted(const std::string& id) {}

   protected:
    ~Observer() override = default;
  };

  static void RegisterProfilePrefs(PrefRegistrySimple* registry,
                                   ShowSidebarOption default_show_option);

  SidebarService(PrefService* prefs,
                 std::unique_ptr<BuiltInItemProvider> built_in_item_provider);
  ~SidebarService() override;

  const std::vector<SidebarItem>& items() const { return items_; }

  void AddNote(const Notes& note);
  void UpdateNote(const Notes& updated_note);
  void DeleteNote(const std::string& id);
  const std::vector<Notes>& GetNotes() const;

  void AddItem(const SidebarItem& item);
  void RemoveItemAt(int index);
  void MoveItem(size_t from, size_t to);

  // Only non-builtin type is editable.
  // `old_item.url` acts like an id to find the item to update - it isn't
  // otherwise required to be the exact, current stored item. Only `url`,
  // `title`, `panel_type` and `use_mobile_user_agent` are applied from
  // `new_item`.
  void UpdateItem(const SidebarItem& old_item, const SidebarItem& new_item);

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // Re-evaluates built-in items and removes any that are no longer
  // available (e.g. disabled by policy).
  void RefreshBuiltInItems();

  std::vector<SidebarItem> GetHiddenDefaultSidebarItems() const;
  ShowSidebarOption GetSidebarShowOption() const;
  void SetSidebarShowOption(ShowSidebarOption show_options);

  bool IsEditableItemAt(size_t index) const;

  SidebarService(const SidebarService&) = delete;
  SidebarService& operator=(const SidebarService&) = delete;

 private:
  FRIEND_TEST_ALL_PREFIXES(SidebarServiceTest, AddRemoveItems);
  FRIEND_TEST_ALL_PREFIXES(SidebarBrowserTest, ItemAddedBubbleAnchorViewTest);
  FRIEND_TEST_ALL_PREFIXES(SidebarBrowserTest, ItemAddedScrollTest);

  // A built-in item this profile offers that no load step has accounted for
  // yet, carrying the position it should take if it has to be inserted.
  struct PendingDefault {
    SidebarItem item;
    size_t default_index = 0;
  };

  // Locates the pending default of `type`. Returns an end iterator if absent.
  static std::vector<PendingDefault>::iterator FindPendingDefault(
      std::vector<PendingDefault>& pending_defaults,
      SidebarItem::BuiltInItemType type);

  // Builds items_ once, at construction.
  void LoadSidebarItems();

  // The three steps of LoadSidebarItems(), which must run in this order.
  //
  // They share `pending_defaults`, seeded with every built-in item this profile
  // offers (see BuiltInItemProvider::GetAvailableItems()). Each step removes
  // the ones it has accounted for, so what survives to the last step is exactly
  // the set this profile has neither been shown nor chosen to hide - that is,
  // items added by a Brave upgrade - and those get added for the first time.

  // Appends what the kSidebarItems pref holds: custom items in full, and
  // built-in items by type only, since the pref stores them purely to preserve
  // the user's ordering. A built-in item is taken from `pending_defaults`
  // rather than from the pref, so it always picks up its current title, url
  // and panel type. Entries that are malformed, or whose built-in type this
  // profile isn't offered, are dropped - prefs outlive both the enum and the
  // set of items available on a given device.
  void LoadStoredItems(std::vector<PendingDefault>& pending_defaults);

  // Drops the built-in items listed in the kSidebarHiddenBuiltInItems pref, so
  // a default the user removed isn't handed back to them on the next launch.
  // Only items still in `pending_defaults` can be hidden; anything the pref
  // names that LoadStoredItems() already placed means the two prefs disagree.
  void RemoveUserHiddenDefaults(std::vector<PendingDefault>& pending_defaults);

  // Inserts whatever is left, each at its default index, so a newly shipped
  // item lands where it was meant to sit rather than at the end. A profile that
  // reordered or removed items may not have that index free, in which case the
  // item goes as close to it as items_ allows.
  void InsertUnseenDefaults(std::vector<PendingDefault>& pending_defaults);

  void UpdateSidebarItemsToPrefStore();
  void LoadNotes();
  void UpdateNotesToPrefStore();
  std::vector<SidebarItem::BuiltInItemType> GetCurrentlyPresentBuiltInTypes()
      const;
  void OnBuiltInItemAvailabilityChanged();
  void OnShowSidebarOptionChanged();

  size_t GetBuiltInItemIndexToInsert(const std::vector<SidebarItem>& items,
                                     const SidebarItem& item) const;

  void AddItemAtForTesting(const SidebarItem& item, size_t index);

  const raw_ref<PrefService> prefs_;

  std::vector<SidebarItem> items_;
  std::vector<Notes> notes_;

  p3a::SidebarP3A sidebar_p3a_;

  const std::unique_ptr<BuiltInItemProvider> built_in_item_provider_;
  base::ObserverList<Observer> observers_;
  PrefChangeRegistrar pref_change_registrar_;
};

}  // namespace sidebar

#endif  // BRAVE_COMPONENTS_SIDEBAR_BROWSER_SIDEBAR_SERVICE_H_
