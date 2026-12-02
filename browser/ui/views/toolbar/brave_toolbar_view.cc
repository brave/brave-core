/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/toolbar/brave_toolbar_view.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/check_is_test.h"
#include "base/check_op.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "brave/app/brave_command_ids.h"
#include "brave/app/vector_icons/vector_icons.h"
#include "brave/browser/ui/little_brave/little_brave_utils.h"
#include "brave/browser/ui/sidebar/sidebar_controller.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/frame/brave_non_client_hit_test_helper.h"
#include "brave/browser/ui/views/frame/focus_mode_top_overlay.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_container_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_region_view.h"
#include "brave/browser/ui/views/little_brave/little_brave_profile_button.h"
#include "brave/browser/ui/views/location_bar/brave_location_bar_view.h"
#include "brave/browser/ui/views/tabs/vertical_tab_utils.h"
#include "brave/browser/ui/views/toolbar/bookmark_button.h"
#include "brave/browser/ui/views/toolbar/side_panel_button.h"
#include "brave/browser/ui/views/workspaces/workspace_button_text.h"
#include "brave/browser/ui/views/workspaces/workspaces_bubble_controller.h"
#include "brave/browser/workspaces/features.h"
#include "brave/browser/workspaces/workspace_service.h"
#include "brave/browser/workspaces/workspace_service_factory.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/vector_icons/vector_icons.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/defaults.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/ui_features.h"
#include "chrome/browser/ui/views/bookmarks/bookmark_bubble_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/profiles/avatar_toolbar_button.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_combo_button.h"
#include "chrome/browser/ui/views/toolbar/browser_app_menu_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_divider.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/common/pref_names.h"
#include "chrome/grit/generated_resources.h"
#include "components/bookmarks/common/bookmark_pref_names.h"
#include "components/prefs/pref_service.h"
#include "ui/base/hit_test.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/window_open_disposition_utils.h"
#include "ui/events/event.h"
#include "ui/views/bubble/bubble_anchor.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/window/hit_test_utils.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/browser/ai_chat/ai_chat_utils.h"
#include "brave/browser/ui/views/toolbar/ai_chat_button.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#endif

#include "brave/browser/ui/screenshot/features.h"
#include "brave/browser/ui/views/toolbar/screenshot_button.h"

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/browser/brave_vpn/brave_vpn_service_factory.h"
#include "brave/browser/ui/views/toolbar/brave_vpn_button.h"
#include "brave/components/brave_vpn/common/pref_names.h"
#endif

#if BUILDFLAG(IS_LINUX)
#include "chrome/common/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/browser/brave_wallet/brave_wallet_context_utils.h"
#include "brave/browser/ui/views/toolbar/wallet_button.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#endif

namespace {
constexpr int kLocationBarMaxWidth = 1080;

double GetLocationBarMarginHPercent(int toolbar_width) {
  double location_bar_margin_h_pc = 0.07;
  if (toolbar_width < 700) {
    location_bar_margin_h_pc = 0;
  } else if (toolbar_width < 850) {
    location_bar_margin_h_pc = 0.03;
  } else if (toolbar_width < 1000) {
    location_bar_margin_h_pc = 0.05;
  }
  return location_bar_margin_h_pc;
}

gfx::Insets CalcLocationBarMargin(int toolbar_width,
                                  int available_location_bar_width,
                                  int location_bar_min_width,
                                  int location_bar_x) {
  // Apply the target margin, adjusting for min and max width of LocationBar
  // Make sure any margin doesn't shrink the LocationBar beyond minimum width
  int location_bar_max_margin_h =
      (available_location_bar_width - location_bar_min_width) / 2;
  int location_bar_margin_h =
      std::min(static_cast<int>(toolbar_width *
                                GetLocationBarMarginHPercent(toolbar_width)),
               location_bar_max_margin_h);
  int location_bar_width =
      available_location_bar_width - (location_bar_margin_h * 2);
  // Allow the margin to expand so LocationBar is restrained to max width
  if (location_bar_width > kLocationBarMaxWidth) {
    location_bar_margin_h += (location_bar_width - kLocationBarMaxWidth) / 2;
    location_bar_width = kLocationBarMaxWidth;
  }

  // Center LocationBar as much as possible within Toolbar
  const int location_bar_toolbar_center_point =
      location_bar_x + location_bar_margin_h + (location_bar_width / 2);
  // Calculate offset - positive for move left and negative for move right
  int location_bar_center_offset =
      location_bar_toolbar_center_point - (toolbar_width / 2);
  // Can't shim more than we have space for, so restrict to margin size
  // or in the case of moving-right, 25% of the space since we want to avoid
  // touching browser actions where possible
  location_bar_center_offset =
      (location_bar_center_offset > 0)
          ? std::min(location_bar_margin_h, location_bar_center_offset)
          : std::max(static_cast<int>(-location_bar_margin_h * .25),
                     location_bar_center_offset);

  // // Apply offset to margin
  const int location_bar_margin_l =
      location_bar_margin_h - location_bar_center_offset;
  const int location_bar_margin_r =
      location_bar_margin_h + location_bar_center_offset;
  return gfx::Insets::TLBR(0, location_bar_margin_l, 0, location_bar_margin_r);
}

bool HasMultipleUserProfiles() {
  ProfileAttributesStorage* profile_storage =
      &g_browser_process->profile_manager()->GetProfileAttributesStorage();
  size_t profile_count = profile_storage->GetNumberOfProfiles();
  return (profile_count != 1);
}

bool IsAvatarButtonHideable(Profile* profile) {
  return !profile->IsIncognitoProfile() && !profile->IsGuestSession() &&
         !profile->IsEnterpriseIsolatedModeProfile();
}

// Brave-specific optional toolbar buttons should hide before the location bar
// is forced to shrink. The location bar uses flex order 1001
// (kLocationBarFlexOrder in toolbar_view.cc); assigning a higher order makes
// these buttons the first to be evicted when horizontal space is tight.
//
// The orientation-aware FlexSpecification constructor is used here so that
// kPreferredSnapToZero applies only to the main (horizontal) axis. The cross
// (vertical) axis uses kPreferred so that height is always granted in full.
// Using the two-argument constructor would apply kPreferredSnapToZero to both
// axes: buttons whose preferred height exceeds the toolbar's cross-axis budget
// (e.g. when a badge image is taller than the base icon) would have their
// height snapped to zero, making them invisible despite having the correct
// width.
void SetBraveButtonFlexBehavior(views::View* btn) {
  constexpr int kBraveOptionalButtonFlexOrder = 1010;
  const views::FlexSpecification kBraveButtonFlex =
      views::FlexSpecification(views::LayoutOrientation::kHorizontal,
                               views::MinimumFlexSizeRule::kPreferredSnapToZero,
                               views::MaximumFlexSizeRule::kPreferred, false,
                               views::MinimumFlexSizeRule::kPreferred)
          .WithOrder(kBraveOptionalButtonFlexOrder);
  btn->SetProperty(views::kFlexBehaviorKey, kBraveButtonFlex);
}

bool SupportsBraveVerticalTabs(BrowserWindowInterface* browser) {
  if (!browser) {
    return false;
  }
  auto* vtc = VerticalTabController::From(browser);
  return vtc && vtc->SupportsBraveVerticalTabs();
}

}  // namespace

class BraveToolbarView::LayoutGuard {
 public:
  explicit LayoutGuard(BraveLocationBarView* b) : bar_(b) {}
  ~LayoutGuard() { set_ignore_layout(false); }

  LayoutGuard(const LayoutGuard&) = delete;
  LayoutGuard& operator=(const LayoutGuard&) = delete;

  void set_ignore_layout(bool ignore) { bar_->set_ignore_layout({}, ignore); }

 private:
  raw_ptr<BraveLocationBarView> bar_ = nullptr;
};

BraveToolbarView::BraveToolbarView(BrowserWindowInterface* browser,
                                   BrowserView* browser_view)
    : ToolbarView(browser, browser_view) {}

BraveToolbarView::~BraveToolbarView() = default;

void BraveToolbarView::Init() {
  ToolbarView::Init();

  // This will allow us to move this window by dragging toolbar.
  // See brave_non_client_hit_test_helper.h
  CHECK_DEREF(BraveNonClientHitTestHelper::From(browser()))
      .RegisterCaptionArea(this);

  // For non-normal mode, we don't have to do any more work.
  if (display_mode_ != DisplayMode::kNormal) {
    brave_initialized_ = true;
    return;
  }

  if (little_brave::IsLittleBrowser(browser_)) {
    InitForLittleBrave();
    brave_initialized_ = true;
    return;
  }

  // `kWebUILocationBar` is force-disabled by us and today only ever enabled by
  // browser tests, so this path isn't be reachable in production.
  // TODO(https://github.com/brave/brave-browser/issues/54461)
  if (!location_bar_view_) {
    CHECK_IS_TEST();
    return;
  }

  Profile* profile = browser()->GetProfile();

  // We don't use divider between extensions container and other toolbar
  // buttons. Upstream conditionally creates |toolbar_divider_|, they check
  // whether it's null or not. So safe to make remove here.
  if (toolbar_divider_) {
    auto view = RemoveChildViewT(toolbar_divider_.get());
    toolbar_divider_ = nullptr;
  }

  // Track changes in profile count
  if (IsAvatarButtonHideable(profile)) {
    profile_observer_.Observe(
        &g_browser_process->profile_manager()->GetProfileAttributesStorage());
  }

  // track changes in bookmarks enabled setting
  edit_bookmarks_enabled_.Init(
      bookmarks::prefs::kEditBookmarksEnabled, profile->GetPrefs(),
      base::BindRepeating(&BraveToolbarView::OnEditBookmarksEnabledChanged,
                          base::Unretained(this)));
  show_bookmarks_button_.Init(
      kShowBookmarksButton, browser_->GetProfile()->GetPrefs(),
      base::BindRepeating(&BraveToolbarView::OnShowBookmarksButtonChanged,
                          base::Unretained(this)));

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  show_wallet_button_.Init(
      brave_wallet::kShowWalletIconOnToolbar,
      browser_->GetProfile()->GetPrefs(),
      base::BindRepeating(&BraveToolbarView::UpdateWalletButtonVisibility,
                          base::Unretained(this)));

  wallet_disabled_by_policy_.Init(
      brave_wallet::kBraveWalletDisabledByPolicy,
      browser_->GetProfile()->GetPrefs(),
      base::BindRepeating(&BraveToolbarView::UpdateWalletButtonVisibility,
                          base::Unretained(this)));

  if (browser_->GetProfile()->IsIncognitoProfile() &&
      !browser_->GetProfile()->IsTor()) {
    wallet_private_window_enabled_.Init(
        brave_wallet::kBraveWalletPrivateWindowsEnabled,
        browser_->GetProfile()->GetPrefs(),
        base::BindRepeating(&BraveToolbarView::UpdateWalletButtonVisibility,
                            base::Unretained(this)));
  }
#endif

  // track changes in wide locationbar setting
  location_bar_is_wide_.Init(
      kLocationBarIsWide, profile->GetPrefs(),
      base::BindRepeating(&BraveToolbarView::OnLocationBarIsWideChanged,
                          base::Unretained(this)));

  compact_horizontal_tabs_.Init(
      brave_tabs::kCompactHorizontalTabs, g_browser_process->local_state(),
      base::BindRepeating(&BraveToolbarView::OnCompactModePrefChanged,
                          base::Unretained(this)));

  if (SupportsBraveVerticalTabs(browser_)) {
    show_vertical_tabs_.Init(prefs::kBraveVerticalTabsEnabled,
                             profile->GetPrefs(),
                             base::BindRepeating(
                                 [](BraveToolbarView* self) {
                                   self->UpdateHorizontalPadding();
                                   self->UpdateVerticalTabToggleVisibility();
                                   self->UpdateVerticalTabTogglePlacement();
                                   self->UpdateComboButtonState();
                                   self->UpdateWorkspaceButtonVisibility();
                                 },
                                 base::Unretained(this)));
    show_title_bar_on_vertical_tabs_.Init(
        prefs::kVerticalTabsShowTitleOnWindow,
        profile->GetOriginalProfile()->GetPrefs(),
        base::BindRepeating(&BraveToolbarView::UpdateHorizontalPadding,
                            base::Unretained(this)));
    vertical_tabs_collapsed_.Init(
        prefs::kVerticalTabsCollapsed, profile->GetPrefs(),
        base::BindRepeating(&BraveToolbarView::UpdateVerticalTabToggleState,
                            base::Unretained(this)));
    vertical_tabs_on_right_.Init(
        prefs::kVerticalTabsOnRight, profile->GetPrefs(),
        base::BindRepeating(&BraveToolbarView::UpdateVerticalTabTogglePlacement,
                            base::Unretained(this)));
    show_vertical_tab_toggle_button_.Init(
        prefs::kVerticalTabsShowToggleButton, profile->GetPrefs(),
        base::BindRepeating(
            &BraveToolbarView::UpdateVerticalTabToggleVisibility,
            base::Unretained(this)));
#if BUILDFLAG(IS_LINUX)
    use_custom_chrome_frame_.Init(
        prefs::kUseCustomChromeFrame, profile->GetOriginalProfile()->GetPrefs(),
        base::BindRepeating(&BraveToolbarView::UpdateHorizontalPadding,
                            base::Unretained(this)));
#endif  // BUILDFLAG(IS_LINUX)
  }

  const auto callback = [](BrowserWindowInterface* browser, int command,
                           const ui::Event& event) {
    chrome::ExecuteCommandWithDisposition(
        browser, command, ui::DispositionFromEventFlags(event.flags()));
  };

  // Add vertical tab toggle button to the left of the back button.
  if (SupportsBraveVerticalTabs(browser_)) {
    auto back_button_index = GetIndexOf(back_);
    vertical_tab_toggle_ =
        AddChildViewAt(std::make_unique<ToolbarButton>(base::BindRepeating(
                           &BraveToolbarView::OnVerticalTabTogglePressed,
                           base::Unretained(this))),
                       back_button_index.value_or(0));
    vertical_tab_toggle_->SetVectorIcon(
        vertical_tabs_collapsed_.GetValue()
            ? kLeoWindowTabsVerticalCollapsedIcon
            : kLeoWindowTabsVerticalExpandedIcon);

    auto target_index = GetIndexOf(vertical_tab_toggle_);
    combo_button_ = AddChildViewAt(
        std::make_unique<TabStripComboButton>(
            browser(), TabStripComboButton::Context::kHorizontalTabStrip),
        *target_index);

    UpdateVerticalTabToggleVisibility();
    UpdateVerticalTabToggleState();
    UpdateComboButtonState();

    CreateWorkspaceButtonIfNeeded();
  }

  bookmark_ =
      AddChildViewAt(std::make_unique<BraveBookmarkButton>(base::BindRepeating(
                         callback, browser_, IDC_BOOKMARK_THIS_TAB)),
                     *GetIndexOf(location_bar_view_));
  bookmark_->SetTriggerableEventFlags(ui::EF_LEFT_MOUSE_BUTTON |
                                      ui::EF_MIDDLE_MOUSE_BUTTON);
  bookmark_->UpdateImageAndText();
  SetBraveButtonFlexBehavior(bookmark_);

  side_panel_ = AddChildViewAt(
      std::make_unique<SidePanelButton>(
          sidebar::SidebarController::From(browser()), profile->GetPrefs()),
      *GetIndexOf(app_menu_button_) - 1);
  SetBraveButtonFlexBehavior(side_panel_);

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  wallet_ =
      AddChildViewAt(std::make_unique<WalletButton>(app_menu_button_, profile),
                     *GetIndexOf(app_menu_button_) - 1);
  wallet_->SetTriggerableEventFlags(ui::EF_LEFT_MOUSE_BUTTON |
                                    ui::EF_MIDDLE_MOUSE_BUTTON);
  wallet_->UpdateImageAndText();
  SetBraveButtonFlexBehavior(wallet_);

  UpdateWalletButtonVisibility();
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
  // Don't check policy status since we're going to
  // setup a watcher for policy pref.
  if (ai_chat::IsAllowedForContext(browser_->GetProfile(), false)) {
    ai_chat_button_ = AddChildViewAt(std::make_unique<AIChatButton>(browser()),
                                     *GetIndexOf(app_menu_button_) - 1);
    SetBraveButtonFlexBehavior(ai_chat_button_);
    show_ai_chat_button_.Init(
        ai_chat::prefs::kBraveAIChatShowToolbarButton,
        browser_->GetProfile()->GetPrefs(),
        base::BindRepeating(&BraveToolbarView::UpdateAIChatButtonVisibility,
                            base::Unretained(this)));
    hide_ai_chat_button_by_policy_.Init(
        ai_chat::prefs::kEnabledByPolicy, profile->GetPrefs(),
        base::BindRepeating(&BraveToolbarView::UpdateAIChatButtonVisibility,
                            base::Unretained(this)));
    UpdateAIChatButtonVisibility();
  }
#endif

  if (screenshot::features::IsScreenshotEnabled()) {
    screenshot_button_ =
        AddChildViewAt(std::make_unique<ScreenshotButton>(browser()),
                       *GetIndexOf(app_menu_button()) - 1);
    SetBraveButtonFlexBehavior(screenshot_button_);
    show_screenshot_button_.Init(
        kShowScreenshotButton, profile->GetPrefs(),
        base::BindRepeating(&BraveToolbarView::OnShowScreenshotButtonChanged,
                            base::Unretained(this)));
    screenshot_button_->SetVisible(show_screenshot_button_.GetValue());
  }

#if BUILDFLAG(ENABLE_BRAVE_VPN)
  if (brave_vpn::BraveVpnServiceFactory::GetForProfile(profile)) {
    brave_vpn_ = AddChildViewAt(std::make_unique<BraveVPNButton>(browser()),
                                *GetIndexOf(app_menu_button_) - 1);
    SetBraveButtonFlexBehavior(brave_vpn_);
    show_brave_vpn_button_.Init(
        brave_vpn::prefs::kBraveVPNShowButton, profile->GetPrefs(),
        base::BindRepeating(&BraveToolbarView::OnVPNButtonVisibilityChanged,
                            base::Unretained(this)));
    hide_brave_vpn_button_by_policy_.Init(
        brave_vpn::prefs::kManagedBraveVPNDisabled, profile->GetPrefs(),
        base::BindRepeating(&BraveToolbarView::OnVPNButtonVisibilityChanged,
                            base::Unretained(this)));
    brave_vpn_->SetVisible(IsBraveVPNButtonVisible());
  }
#endif

  // Make sure that avatar button is located right before the app menu.
  if (auto* avatar_button = avatar_toolbar_button()) {
    ReorderChildView(avatar_button, *GetIndexOf(app_menu_button_) - 1);
  }

  if (SupportsBraveVerticalTabs(browser_)) {
    UpdateVerticalTabTogglePlacement();
  }

  brave_initialized_ = true;
  UpdateHorizontalPadding();
}

void BraveToolbarView::InitForLittleBrave() {
  // See the comment in Init() about `toolbar_divider_`.
  if (toolbar_divider_) {
    auto view = RemoveChildViewT(toolbar_divider_.get());
    toolbar_divider_ = nullptr;
  }

  location_bar_is_wide_.Init(
      kLocationBarIsWide, browser_->GetProfile()->GetPrefs(),
      base::BindRepeating(&BraveToolbarView::OnLocationBarIsWideChanged,
                          base::Unretained(this)));

  open_in_brave_button_ = AddChildViewAt(
      std::make_unique<ToolbarButton>(base::BindRepeating(
          [](BrowserWindowInterface* browser, const ui::Event& event) {
            chrome::ExecuteCommandWithDisposition(
                browser, IDC_OPEN_LITTLE_BRAVE_IN_BRAVE,
                ui::DispositionFromEventFlags(event.flags()));
          },
          browser_)),
      *GetIndexOf(app_menu_button_));
  open_in_brave_button_->SetVectorIcon(kLeoLaunchIcon);
  // Show the label as a highlight so the button reads as the window's main
  // action.
  open_in_brave_button_->SetHighlight(
      l10n_util::GetStringUTF16(IDS_LITTLE_BRAVE_OPEN_IN_BRAVE), std::nullopt);
  open_in_brave_button_->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_LITTLE_BRAVE_OPEN_IN_BRAVE_TOOLTIP));

  // Switches the window to another profile, left of the app menu.
  little_brave_profile_button_ = AddChildViewAt(
      std::make_unique<little_brave::LittleBraveProfileButton>(browser_),
      *GetIndexOf(app_menu_button_));
}

#if BUILDFLAG(ENABLE_BRAVE_VPN)
bool BraveToolbarView::IsBraveVPNButtonVisible() const {
  return show_brave_vpn_button_.GetValue() &&
         !hide_brave_vpn_button_by_policy_.GetValue();
}
void BraveToolbarView::OnVPNButtonVisibilityChanged() {
  DCHECK(brave_vpn_);
  brave_vpn_->SetVisible(IsBraveVPNButtonVisible());
}
#endif

void BraveToolbarView::OnEditBookmarksEnabledChanged() {
  DCHECK_EQ(DisplayMode::kNormal, display_mode_);
  Update(nullptr);
}

void BraveToolbarView::OnShowBookmarksButtonChanged() {
  if (!bookmark_) {
    return;
  }

  UpdateBookmarkVisibility();
}

void BraveToolbarView::OnShowScreenshotButtonChanged() {
  CHECK(screenshot_button_);
  screenshot_button_->SetVisible(show_screenshot_button_.GetValue());
}

void BraveToolbarView::OnLocationBarIsWideChanged() {
  DCHECK_EQ(DisplayMode::kNormal, display_mode_);

  DeprecatedLayoutImmediately();
  SchedulePaint();
}

void BraveToolbarView::OnCompactModePrefChanged() {
  PreferredSizeChanged();
  InvalidateLayout();
}

void BraveToolbarView::OnProfileAdded(const base::FilePath& profile_path) {
  Update(nullptr);
}

void BraveToolbarView::OnProfileWasRemoved(const base::FilePath& profile_path,
                                           const std::u16string& profile_name) {
  Update(nullptr);
}

void BraveToolbarView::Update(content::WebContents* tab) {
  ToolbarView::Update(tab);

  // Decide whether to show the bookmark button
  UpdateBookmarkVisibility();

  // Remove avatar menu if only a single user profile exists.
  // Always show if private / tor / guest window, as an indicator.
  auto* avatar_button = avatar_toolbar_button();
  if (avatar_button) {
    auto* profile = browser_->GetProfile();
    const bool should_show_profile =
        !IsAvatarButtonHideable(profile) || HasMultipleUserProfiles();
    avatar_button->SetVisible(should_show_profile);
  }
}

void BraveToolbarView::UpdateBookmarkVisibility() {
  if (!bookmark_) {
    return;
  }

  DCHECK_EQ(DisplayMode::kNormal, display_mode_);
  bookmark_->SetVisible(browser_defaults::bookmarks_enabled &&
                        edit_bookmarks_enabled_.GetValue() &&
                        show_bookmarks_button_.GetValue());
}

void BraveToolbarView::UpdateHorizontalPadding() {
  if (!brave_initialized_) {
    return;
  }

  // In vertical tabs mode the toolbar rises into the row occupied by the OS
  // caption buttons, so a border insets the toolbar's contents by the caption
  // button widths. The border is not needed when the vertical tabs title bar is
  // shown, or when the top container is hosted in the Focus Mode top overlay.
  // In the latter case, upstream's "top container reparented" layout branch
  // takes care of the insets.
  auto* vtc = VerticalTabController::From(browser_);
  const bool should_show_vertical_tabs =
      vtc && vtc->ShouldShowBraveVerticalTabs();
  const bool should_show_title_bar_for_vertical_tabs =
      vtc && vtc->ShouldShowWindowTitleForVerticalTabs();
  if (!should_show_vertical_tabs || should_show_title_bar_for_vertical_tabs ||
      IsFocusModeOverlayActive()) {
    SetBorder(nullptr);
    return;
  }

  const gfx::Insets current_insets = GetInsets();
  auto [leading, trailing] = tabs::utils::GetLeadingTrailingCaptionButtonWidth(
      browser_view_->browser_widget());

  // Skip the SetBorder() call if insets are already correct. Layout triggers
  // this method and SetBorder() would invalidate layout again, causing a loop.
  if (current_insets.left() == leading && current_insets.right() == trailing) {
    return;
  }
  SetBorder(views::CreateEmptyBorder(
      gfx::Insets().set_left(leading).set_right(trailing)));
}

void BraveToolbarView::ShowBookmarkBubble(const GURL& url,
                                          bool already_bookmarked) {
  // Show BookmarkBubble attached to Brave's bookmark button
  // or the location bar if there is no bookmark button
  // (i.e. in non-normal display mode).
  views::View* anchor_view = location_bar_view_;
  if (bookmark_ && bookmark_->GetVisible()) {
    anchor_view = bookmark_;
  }

  // Passing `nullptr` to `highlighted_button` as this argument only gets used
  // by the legacy page action framework.
  BookmarkBubbleView::ShowBubble(
      views::BubbleAnchor(anchor_view), GetWebContents(),
      /*highlighted_button=*/nullptr, browser_, url, already_bookmarked);
}

void BraveToolbarView::SetCollapsedToLocationBar(bool collapsed) {
  if (collapsed == collapsed_to_location_bar_) {
    return;
  }
  collapsed_to_location_bar_ = collapsed;

  if (!collapsed) {
    auto hidden = std::move(hidden_while_collapsed_);
    for (const auto& tracker : hidden) {
      if (views::View* view = tracker->view()) {
        view->SetVisible(true);
      }
    }
    return;
  }

  for (views::View* child : children()) {
    if (child != location_bar_view_ && child->GetVisible()) {
      hidden_while_collapsed_.push_back(
          std::make_unique<views::ViewTracker>(child));
      child->SetVisible(false);
    }
  }
}

void BraveToolbarView::ChildVisibilityChanged(views::View* child) {
  // Keep views that show up later (e.g. extension or download buttons) hidden
  // while collapsed to the location bar, and show them on expanding.
  if (collapsed_to_location_bar_ && child != location_bar_view_ &&
      child->GetVisible()) {
    hidden_while_collapsed_.push_back(
        std::make_unique<views::ViewTracker>(child));
    child->SetVisible(false);
    return;
  }
  ToolbarView::ChildVisibilityChanged(child);
}

void BraveToolbarView::VisibilityChanged(views::View* starting_from,
                                         bool visible) {
  ToolbarView::VisibilityChanged(starting_from, visible);
  if (visible) {
    // Ink drop highlight is cleared whenever visibility changes, so re-apply.
    UpdateVerticalTabToggleState();
  }
}

void BraveToolbarView::Layout(PassKey) {
  if (!brave_initialized_ || display_mode_ != DisplayMode::kNormal) {
    LayoutSuperclass<ToolbarView>(this);
    return;
  }

  // In this Layout, location bar's rect is set twice.
  // First one is by upstream's flex layout.
  // That rect fits for wide address bar.
  // If wide address bar option is off, narrow rect
  // is set again by ResetLocationBarBounds().
  // Whenever location bar's rect is updated, it could change
  // omnibox popup's position because that popup is anchored to
  // location bar. So, need to prevent layout with first rect
  // if wide address bar option is off.
  // TODO(https://github.com/brave/brave-browser/issues/48810): Refactor to do
  // layout once.
  LayoutGuard guard(static_cast<BraveLocationBarView*>(location_bar_view_));
  if (!location_bar_is_wide_.GetValue()) {
    guard.set_ignore_layout(true);
  }

  LayoutSuperclass<ToolbarView>(this);

  if (!location_bar_is_wide_.GetValue()) {
    guard.set_ignore_layout(false);
    ResetLocationBarBounds();
    ResetBookmarkButtonBounds();
  }
}

void BraveToolbarView::ResetLocationBarBounds() {
  DCHECK_EQ(DisplayMode::kNormal, display_mode_);

  // Calculate proper location bar's margin and set its bounds.
  const gfx::Insets margin = CalcLocationBarMargin(
      width(), location_bar_view_->width(),
      location_bar_view_->GetMinimumSize().width(), location_bar_view_->x());

  // When the window is at minimum width, GetLocationBarMarginHPercent()
  // returns 0, so ResetLocationBarBounds() produces the same bounds and
  // SetBoundsRect() exits early without calling LayoutImmediately(). In that
  // case BraveLocationBarView::Layout() is never called in this pass and
  // children keep stale positions from a previous wider layout, which can
  // place Brave-specific views outside the bar's bounds.
  // Only call InvalidateLayout() in that zero-margin case; calling it
  // unconditionally causes spurious re-layouts on every hover/paint pass,
  // which moves anchor views and makes anchored bubbles flicker.
  if (margin.IsEmpty()) {
    // Only the location bar needs layout here; pass true to prevent the
    // invalidation from propagating to the parent toolbar.
    // views::View::InvalidateLayout() is called explicitly because
    // LocationBarView::InvalidateLayout() shadows the base-class bool overload.
    location_bar_view_->views::View::InvalidateLayout(
        /*avoid_propagate_during_layout*/ true);
  }
  location_bar_view_->SetBounds(location_bar_view_->x() + margin.left(),
                                location_bar_view_->y(),
                                location_bar_view_->width() - margin.width(),
                                location_bar_view_->height());
}

void BraveToolbarView::ResetBookmarkButtonBounds() {
  DCHECK_EQ(DisplayMode::kNormal, display_mode_);

  int button_right_margin =
      GetLayoutConstant(LayoutConstant::kLocationBarMargin);

  if (bookmark_ && bookmark_->GetVisible()) {
    const int bookmark_width = bookmark_->GetPreferredSize().width();
    const int bookmark_x =
        location_bar_view_->x() - bookmark_width - button_right_margin;
    bookmark_->SetX(bookmark_x);
  }
}

#if BUILDFLAG(ENABLE_AI_CHAT)
void BraveToolbarView::UpdateAIChatButtonVisibility() {
  bool should_show = ai_chat::IsAllowedForContext(browser()->GetProfile()) &&
                     show_ai_chat_button_.GetValue();
  ai_chat_button_->SetVisible(should_show);
}
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
void BraveToolbarView::UpdateWalletButtonVisibility() {
  Profile* profile = browser()->GetProfile();
  if (brave_wallet::IsAllowedForContext(profile)) {
    // Hide all if user wants to hide.
    if (!show_wallet_button_.GetValue()) {
      wallet_->SetVisible(false);
      return;
    }

    if (!profile->IsIncognitoProfile()) {
      wallet_->SetVisible(true);
      return;
    }

    wallet_->SetVisible(wallet_private_window_enabled_.GetValue());
    return;
  }

  wallet_->SetVisible(false);
}
#endif

void BraveToolbarView::UpdateVerticalTabToggleVisibility() {
  if (!vertical_tab_toggle_) {
    return;
  }

  vertical_tab_toggle_->SetVisible(VerticalTabController::From(browser_)
                                       ->ShouldShowVerticalTabToggleButton());
}

void BraveToolbarView::UpdateVerticalTabTogglePlacement() {
  // Callers must gate on `SupportsBraveVerticalTabs(browser_)`, which both
  // ensures we're in `DisplayMode::kNormal` (other modes early-return from
  // `Init()` before the toggle is created).
  CHECK(vertical_tab_toggle_);

  const std::optional<size_t> toggle_idx = GetIndexOf(vertical_tab_toggle_);
  CHECK(toggle_idx.has_value());

  // The vertical tab strip is placed by physical position and does not mirror
  // in RTL: `kVerticalTabsOnRight` means physically right regardless of UI
  // direction. The toolbar container, however, lays out children with a
  // horizontal `views::FlexLayout` which mirrors logical child indices in RTL
  // (logical index 0 renders on the visual right). To keep the toggle on the
  // same physical side as the strip, invert the placement choice when the UI
  // is RTL.
  auto* vtc = VerticalTabController::From(browser_);
  const bool place_near_app_menu =
      vtc && vtc->IsVerticalTabOnRight() != base::i18n::IsRTL();

  size_t target_idx = 0;
  if (place_near_app_menu) {
    const auto menu_idx = GetIndexOf(app_menu_button_);
    CHECK(menu_idx.has_value());
    CHECK_GT(*menu_idx, 0u);
    target_idx = *menu_idx - 1;
  } else {
    // Pin index 0 for the leading edge so placement does not depend on the
    // back button's child index (forward is pinnable today; back could become
    // pinnable upstream). Computing `back_idx - 1` would risk CHECK failures or
    // surprising order if navigation-button pinning changes.
    target_idx = 0;
  }

  if (*toggle_idx == target_idx) {
    return;
  }

  ReorderChildView(vertical_tab_toggle_, target_idx);

  // Workspace button is always relative to the vertical tabs toggle button.
  UpdateWorkspaceButtonPlacement();
}

void BraveToolbarView::UpdateVerticalTabToggleState() {
  if (!vertical_tab_toggle_) {
    return;
  }

  const bool is_expanded = !vertical_tabs_collapsed_.GetValue();
  vertical_tab_toggle_->SetVectorIcon(
      is_expanded ? kLeoWindowTabsVerticalExpandedIcon
                  : kLeoWindowTabsVerticalCollapsedIcon);
  vertical_tab_toggle_->SetTooltipText(l10n_util::GetStringUTF16(
      is_expanded ? IDS_VERTICAL_TABS_MINIMIZE : IDS_VERTICAL_TABS_EXPAND));
  vertical_tab_toggle_->SetAccessibleName(l10n_util::GetStringUTF16(
      is_expanded ? IDS_VERTICAL_TABS_MINIMIZE : IDS_VERTICAL_TABS_EXPAND));
}

void BraveToolbarView::OnVerticalTabTogglePressed() {
  auto* brave_browser_view =
      BraveBrowserView::From(BrowserView::GetBrowserViewForBrowser(browser_));
  if (!brave_browser_view) {
    return;
  }

  auto* container_view =
      brave_browser_view->vertical_tab_strip_container_view();
  if (!container_view) {
    return;
  }

  auto* region_view = container_view->vertical_tab_strip_region_view();
  if (!region_view) {
    return;
  }

  region_view->ToggleState();
}

void BraveToolbarView::CreateWorkspaceButtonIfNeeded() {
  // Only show the spaces button if the feature is enabled and this is a regular
  // browser window (not private, not PWA/popup/PIP/etc).
  if (!base::FeatureList::IsEnabled(features::kWorkspaces) ||
      browser_->GetType() != BrowserWindowInterface::Type::TYPE_NORMAL ||
      browser_->GetProfile()->IsOffTheRecord()) {
    return;
  }
  // The button only shows what the service knows, so without one there is
  // nothing for it to do. Checked here so the label code can rely on it.
  auto* service =
      WorkspaceServiceFactory::GetForProfile(browser_->GetProfile());
  if (!service) {
    return;
  }

  auto toggle_idx = GetIndexOf(vertical_tab_toggle_);
  CHECK(toggle_idx.has_value());
  workspaces_button_ =
      AddChildViewAt(std::make_unique<ToolbarButton>(base::BindRepeating(
                         &BraveToolbarView::OnWorkspacesButtonPressed,
                         base::Unretained(this))),
                     *toggle_idx + 1);
  workspaces_button_->SetVectorIcon(kLeoSpacesIcon);
  workspaces_button_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_ACCNAME_WORKSPACES_BUTTON));
  workspaces_button_->SetVisible(
      VerticalTabController::From(browser_)->ShouldShowBraveVerticalTabs());

  workspaces_changed_subscription_ = service->RegisterWorkspacesChanged(
      base::BindRepeating(&BraveToolbarView::UpdateWorkspaceButtonLabel,
                          base::Unretained(this)));
  UpdateWorkspaceButtonLabel();
}

void BraveToolbarView::UpdateWorkspaceButtonLabel() {
  if (!workspaces_button_) {
    return;
  }
  // The button is only created when the service exists.
  auto* service =
      WorkspaceServiceFactory::GetForProfile(browser_->GetProfile());
  CHECK(service);
  const WorkspaceButtonText text = GetWorkspaceButtonText(
      service->GetWorkspaceNameForWindow(browser_->GetSessionID()));
  // Set every time: two long names can shorten to the same label.
  workspaces_button_->SetTooltipText(text.tooltip);
  if (text.label == workspaces_button_->GetText()) {
    return;
  }
  // ToolbarButton keeps SetText() to itself; SetHighlight() is how callers
  // give it a label. Passing an empty string clears it back to the icon.
  // Each call rebuilds the button's background and border, so it is worth
  // skipping when nothing changed.
  workspaces_button_->SetHighlight(text.label,
                                   /*highlight_color=*/std::nullopt);
}

void BraveToolbarView::OnWorkspacesButtonPressed() {
  auto* controller = WorkspacesBubbleController::From(browser_);
  CHECK(controller);
  controller->ShowBubble(workspaces_button_, browser_);
}

void BraveToolbarView::UpdateWorkspaceButtonVisibility() {
  if (!workspaces_button_) {
    return;
  }
  workspaces_button_->SetVisible(
      VerticalTabController::From(browser_)->ShouldShowBraveVerticalTabs());
}

void BraveToolbarView::UpdateWorkspaceButtonPlacement() {
  CHECK(vertical_tab_toggle_);
  if (!workspaces_button_) {
    return;
  }

  const auto vertical_tab_toggle_index = GetIndexOf(vertical_tab_toggle_);
  CHECK(vertical_tab_toggle_index.has_value());

  const auto workspace_index = GetIndexOf(workspaces_button_);
  CHECK(workspace_index.has_value());

  // Folks can have vertical tabs on LEFT (default) or on the right. The spaces
  // button should always come AFTER (to the right) of the vertical tab toggle
  // in either case.
  //
  // When vertical tab position is changed from left to right, the spaces
  // button is already in the view hierarchy (on the left) and has a lower
  // index than the vertical tab toggle (which moved to the right when
  // UpdateVerticalTabTogglePlacement ran). When ReorderChildView is called,
  // the spaces button is removed and the indices shift. +1 not needed.
  const size_t new_index = (*workspace_index < *vertical_tab_toggle_index)
                               ? *vertical_tab_toggle_index
                               : *vertical_tab_toggle_index + 1;
  ReorderChildView(workspaces_button_, new_index);
}

void BraveToolbarView::UpdateComboButtonState() {
  if (!combo_button_) {
    return;
  }

  auto* vtc = VerticalTabController::From(browser_);
  combo_button_->SetVisible(vtc && vtc->ShouldShowBraveVerticalTabs());
}

bool BraveToolbarView::IsFocusModeOverlayActive() const {
  auto* brave_browser_view = BraveBrowserView::From(browser_view_);
  if (!brave_browser_view) {
    return false;
  }
  auto* overlay = brave_browser_view->focus_mode_top_overlay();
  return overlay && overlay->active();
}

BEGIN_METADATA(BraveToolbarView)
END_METADATA
