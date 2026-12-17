/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_SIDEBAR_BROWSER_SIDEBAR_ITEM_H_
#define BRAVE_COMPONENTS_SIDEBAR_BROWSER_SIDEBAR_ITEM_H_

#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/sidebar/common/features.h"
#include "url/gurl.h"

namespace sidebar {

struct SidebarItem {
  enum class Type {
    kTypeBuiltIn,
    kTypeWeb,
  };

  // How the item opens when its sidebar icon is clicked. Orthogonal to Type:
  // a built-in item can open either kind of panel.
  enum class PanelType {
    // Opens in a tab.
    kNone,
    // Opens the SidePanelEntry registered for `built_in_item_type`. Only
    // built-in items can have one.
    kSidePanel,
    // Loads `url` in the sidebar web panel.
    kWebPanel,
  };

  // Underlying values are used as id of items, and are persisted in the
  // kSidebarItems pref. A new item can be added with the next unused value,
  // but never renumber or reuse an existing one - a profile may still have the
  // old value stored. Values are explicit so that conditionally compiled items
  // don't shift the ones after them. 5 is retired (was kHistory).
  enum class BuiltInItemType {
    kNone = 0,
#if BUILDFLAG(ENABLE_BRAVE_TALK)
    kBraveTalk = 1,
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    kWallet = 2,
#endif
    kBookmarks = 3,
    kReadingList = 4,
#if BUILDFLAG(ENABLE_PLAYLIST)
    kPlaylist = 6,
#endif
#if BUILDFLAG(ENABLE_AI_CHAT)
    kChatUI = 7,
#endif
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
    kBraveNews = 8,
#endif
  };

  // Count of built-in items based on enabled features.
  static constexpr size_t kBuiltInItemsCount = 2  // kBookmarks, kReadingList
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
                                               + 1  // kWallet
#endif
#if BUILDFLAG(ENABLE_PLAYLIST)
                                               + 1  // kPlaylist
#endif
#if BUILDFLAG(ENABLE_AI_CHAT)
                                               + 1  // kChatUI
#endif
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
                                               + 1  // kBraveNews
#endif
#if BUILDFLAG(ENABLE_BRAVE_TALK)
                                               + 1  // kBraveTalk
#endif
      ;

  // `url` is empty for built-in items that have no page of their own.
  static SidebarItem CreateBuiltInItem(BuiltInItemType built_in_item_type,
                                       const std::u16string& title,
                                       PanelType panel_type,
                                       const GURL& url = GURL());

  // Custom items. Always kTypeWeb without a built-in item type.
  static SidebarItem CreateWebPanelItem(const GURL& url,
                                        const std::u16string& title);
  static SidebarItem CreateWebTabItem(const GURL& url,
                                      const std::u16string& title);

  SidebarItem();
  SidebarItem(const SidebarItem&);
  SidebarItem& operator=(const SidebarItem&);
  SidebarItem(SidebarItem&&);
  SidebarItem& operator=(SidebarItem&&);
  ~SidebarItem();

  bool is_built_in_type() const {
    return type == SidebarItem::Type::kTypeBuiltIn;
  }
  bool is_web_type() const { return type == SidebarItem::Type::kTypeWeb; }
  bool is_side_panel_type() const {
    return panel_type == PanelType::kSidePanel;
  }
  // Web panel items open in a tab while the feature is off.
  bool is_web_panel_type() const {
    return panel_type == PanelType::kWebPanel &&
           base::FeatureList::IsEnabled(features::kSidebarWebPanel);
  }
  bool opens_in_panel() const {
    return is_side_panel_type() || is_web_panel_type();
  }
  bool IsValidItem() const;

  bool operator==(const SidebarItem& item) const;

  GURL url;
  Type type = Type::kTypeBuiltIn;
  BuiltInItemType built_in_item_type = BuiltInItemType::kNone;
  std::u16string title;
  PanelType panel_type = PanelType::kNone;
  // Only meaningful when is_web_panel_type(). Web panels load desktop by
  // default; this requests the mobile user agent instead.
  bool use_mobile_user_agent = false;
};

}  // namespace sidebar

#endif  // BRAVE_COMPONENTS_SIDEBAR_BROWSER_SIDEBAR_ITEM_H_
