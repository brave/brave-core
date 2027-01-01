/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/page_info/brave_page_info_bubble_view.h"

#include "base/check.h"
#include "brave/browser/brave_shields/brave_shields_settings_service_factory.h"
#include "brave/browser/ui/page_info/features.h"
#include "brave/browser/ui/views/page_info/brave_shields_page_info_view.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/page_info/page_info_view_factory.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_handle.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/view_class_properties.h"

using Tab = BravePageInfoTabSwitcher::Tab;

BravePageInfoBubbleView::~BravePageInfoBubbleView() {
  if (auto* shields_tab_helper = GetShieldsTabHelper()) {
    shields_tab_helper->RemoveObserver(this);
  }
}

void BravePageInfoBubbleView::OpenShieldsPageAfterRepeatedReloads() {
  shields_page_view_->ShowRepeatedReloadsView();
  SwitchToTab(Tab::kShields);
}

void BravePageInfoBubbleView::OpenMainPage(
    base::OnceClosure initialized_callback) {
  PageInfoBubbleView::OpenMainPage(std::move(initialized_callback));
  CustomizeChromiumViews();
  SizeToContents();
}

void BravePageInfoBubbleView::AnnouncePageOpened(std::u16string announcement) {
  // This method is called after any PageInfo subpage is opened and allows us to
  // customize child views added by the superclass.
  PageInfoBubbleView::AnnouncePageOpened(std::move(announcement));

  if (!customize_view_) {
    return;
  }

  CustomizeChromiumViews();
  SizeToContents();

  // When a subpage is opened programmatically (e.g. when the page info bubble
  // is opened directly to a subpage), ensure that the Site Settings tab is
  // active.
  SwitchToTab(Tab::kSiteSettings);
}

gfx::Size BravePageInfoBubbleView::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  gfx::Size size = PageInfoBubbleView::CalculatePreferredSize(available_size);

  if (shields_page_view_) {
    // If the shields panel is visible, use its preferred width, which can vary
    // depending on the user's "page zoom" setting.
    if (shields_page_view_->GetVisible()) {
      auto shields_size = shields_page_view_->GetPreferredSize(available_size);
      size.set_width(shields_size.width());
    }
    // This bubble needs to be wider than the parent class in order to show the
    // full tab switcher and Shields content.
    constexpr int kMinBubbleWidth = 388;
    size.set_width(std::max(size.width(), kMinBubbleWidth));
  }

  return size;
}

void BravePageInfoBubbleView::ChildPreferredSizeChanged(View* child) {
  // When child preferred sizes change (e.g. when the Shields page view is auto
  // resized), we need to make sure that layout caches are dropped before
  // calculating the size of the bubble.
  InvalidateLayout();
  SizeToContents();
}

void BravePageInfoBubbleView::PrimaryPageChanged(content::Page& page) {
  // The superclass closes the bubble when this event occurs. Since we are
  // displaying the Shields UI and we want users to be able to toggle Shields
  // settings (which reloads the page) without closing the bubble, do nothing
  // here and let `DidFinishNavigation` determine whether to close the bubble.
}

void BravePageInfoBubbleView::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  // Returns true if the page info bubble should be closed for this navigation.
  // Although we want to leave the bubble open when the user toggles Shields
  // settings, we must be careful to not allow the superclass to display stale
  // site information.
  auto should_close_bubble = [&]() {
    // We can ignore any navigation that is not a primary page change.
    const bool is_page_change = navigation_handle->IsInPrimaryMainFrame() &&
                                !navigation_handle->IsSameDocument() &&
                                navigation_handle->HasCommitted();
    if (!is_page_change) {
      return false;
    }

    // Close the bubble if we are not customizing the base view.
    if (!customize_view_) {
      return true;
    }

    // Always close the bubble if this is a cross-origin navigation, regardless
    // of any other considerations.
    if (!navigation_handle->IsSameOrigin()) {
      return true;
    }

    // We can leave the bubble open if this is a reload (e.g. the user has
    // made a change to Shields settings for the current tab).
    if (navigation_handle->GetReloadType() != content::ReloadType::NONE) {
      return false;
    }

    return true;
  };

  if (should_close_bubble()) {
    CloseBubble();
  }
}

void BravePageInfoBubbleView::OnResourcesChanged() {
  CHECK(tab_switcher_);
  tab_switcher_->SetShieldsEnabled(IsShieldsEnabledForWebContents());
}

void BravePageInfoBubbleView::OnShieldsEnabledChanged() {
  CHECK(tab_switcher_);
  tab_switcher_->SetShieldsEnabled(IsShieldsEnabledForWebContents());
}

Tab BravePageInfoBubbleView::GetInitialTab() {
  if (IsSiteSettingsSubpageActive() || IsDisplayingSecurityInfo()) {
    return Tab::kSiteSettings;
  }
  return Tab::kShields;
}

void BravePageInfoBubbleView::InitializeView() {
  customize_view_ =
      page_info::features::IsShowBraveShieldsInPageInfoEnabled() &&
      BraveShieldsPageInfoView::ShouldShowForWebContents(web_contents());

  if (!customize_view_) {
    return;
  }

  // Obtain a reference to the Shields tab helper and observe it.  This will
  // allow us to customize the view based on the current Shields status.
  auto* shields_tab_helper = GetShieldsTabHelper();
  CHECK(shields_tab_helper);
  shields_tab_helper->AddObserver(this);

  CustomizeChromiumViews();

  // Remove the top margin set by the parent class.
  set_margins(gfx::Insets());

  // Add the tab switcher at the top of the bubble.
  auto tab_switcher =
      std::make_unique<BravePageInfoTabSwitcher>(base::BindRepeating(
          &BravePageInfoBubbleView::SwitchToTab, base::Unretained(this)));
  tab_switcher_ = AddChildViewAt(std::move(tab_switcher), 0);
  tab_switcher_->SetCurrentTab(GetInitialTab());

  OnShieldsEnabledChanged();

  // Add the Brave Shields view.
  auto* tab_interface = tabs::TabInterface::GetFromContents(web_contents());
  shields_page_view_ = AddChildView(std::make_unique<BraveShieldsPageInfoView>(
      tab_interface->GetBrowserWindowInterface(),
      base::BindRepeating(&PageInfoBubbleView::CloseBubble,
                          base::Unretained(this))));

  UpdateContentVisibilityForCurrentTab();
  SizeToContents();
}

void BravePageInfoBubbleView::CustomizeChromiumViews() {
  if (!customize_view_) {
    return;
  }

  // Hide the close button in the page header for the main page or any subpage.
  auto* close_button =
      GetViewByID(PageInfoViewFactory::VIEW_ID_PAGE_INFO_CLOSE_BUTTON);
  if (close_button) {
    close_button->SetVisible(false);
  }

  // Find the first site settings content child and set its top margin.
  for (views::View* child : children()) {
    if (IsSiteSettingsChildView(child)) {
      const int top_margin = IsSiteSettingsSubpageActive() ? 16 : 8;
      child->SetProperty(views::kMarginsKey, gfx::Insets().set_top(top_margin));
      break;
    }
  }
}

void BravePageInfoBubbleView::SwitchToTab(Tab tab) {
  CHECK(tab_switcher_);
  tab_switcher_->SetCurrentTab(tab);
  UpdateContentVisibilityForCurrentTab();
  SizeToContents();
}

void BravePageInfoBubbleView::UpdateContentVisibilityForCurrentTab() {
  CHECK(tab_switcher_);
  Tab current_tab = tab_switcher_->GetCurrentTab();

  // Show/hide the Brave Shields page.
  CHECK(shields_page_view_);
  shields_page_view_->SetVisible(current_tab == Tab::kShields);

  // Show/hide Chromium page info content.
  for (views::View* child : children()) {
    if (IsSiteSettingsChildView(child)) {
      child->SetVisible(current_tab == Tab::kSiteSettings);
    }
  }
}

bool BravePageInfoBubbleView::IsSiteSettingsChildView(views::View* view) const {
  return view->parent() == this && view != tab_switcher_ &&
         view != shields_page_view_;
}

bool BravePageInfoBubbleView::IsSiteSettingsSubpageActive() const {
  // If a back button exists in the view tree, then we known that the view is
  // displaying a subpage.
  auto* back_button =
      GetViewByID(PageInfoViewFactory::VIEW_ID_PAGE_INFO_BACK_BUTTON);
  return back_button;
}

brave_shields::BraveShieldsTabHelper*
BravePageInfoBubbleView::GetShieldsTabHelper() {
  if (!web_contents()) {
    return nullptr;
  }
  return brave_shields::BraveShieldsTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(web_contents()));
}

bool BravePageInfoBubbleView::IsShieldsEnabledForWebContents() {
  auto* tab_helper = GetShieldsTabHelper();
  if (!tab_helper) {
    return false;
  }
  auto* shields_settings = BraveShieldsSettingsServiceFactory::GetForProfile(
      Profile::FromBrowserContext(web_contents()->GetBrowserContext()));
  CHECK(shields_settings);
  return shields_settings->IsBraveShieldsEnabled(
      tab_helper->GetCurrentSiteURL());
}

bool BravePageInfoBubbleView::IsDisplayingSecurityInfo() {
  return GetViewByID(
      PageInfoViewFactory::VIEW_ID_PAGE_INFO_SECURITY_DETAILS_LABEL);
}

BEGIN_METADATA(BravePageInfoBubbleView)
END_METADATA
