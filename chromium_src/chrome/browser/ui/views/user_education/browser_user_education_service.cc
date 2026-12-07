/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/views/user_education/browser_user_education_service.h"

#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_element_identifiers.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/user_education/impl/browser_user_education_context.h"
#include "components/feature_engagement/public/feature_constants.h"
#include "components/grit/brave_components_strings.h"
#include "components/strings/grit/components_strings.h"
#include "components/user_education/common/feature_promo/feature_promo_handle.h"
#include "components/user_education/common/feature_promo/feature_promo_registry.h"
#include "components/user_education/common/feature_promo/feature_promo_specification.h"
#include "components/user_education/common/user_education_context.h"
#include "ui/base/interaction/element_tracker.h"

// This override allows Brave to register its own in-product help features with
// the user education system's feature promo registry.

// Duplicate tab highlight promo hooks. Defined in
// brave/browser/ui/views/tabs/brave_browser_tab_strip_controller.cc so that
// this file doesn't depend on Brave's tab views.
namespace brave_tabs {
ui::TrackedElement* GetDuplicateTabHighlightPromoAnchor(
    const ui::ElementTracker::ElementList& elements);
user_education::HelpBubbleArrow GetDuplicateTabHighlightPromoArrow(
    const ui::TrackedElement* anchor_element);
void EnableDuplicateTabHighlight(BrowserWindowInterface* browser);
}  // namespace brave_tabs

namespace {

// Registers Brave-specific in-product help features.
void MaybeRegisterBraveFeaturePromos(
    user_education::FeaturePromoRegistry& registry,
    Profile* profile) {
  using user_education::FeaturePromoSpecification;
  using user_education::HelpBubbleArrow;

  // IPH for Brave Shields in Page Info.
  registry.RegisterFeature(std::move(
      FeaturePromoSpecification::CreateForToastPromo(
          feature_engagement::kIPHBraveShieldsInPageInfoFeature,
          kLocationIconElementId, IDS_BRAVE_SHIELDS_PAGE_INFO_IPH_TEXT,
          IDS_BRAVE_SHIELDS_PAGE_INFO_IPH_SCREENREADER_TEXT,
          FeaturePromoSpecification::AcceleratorInfo())
          .SetBubbleArrow(HelpBubbleArrow::kBottomCenter)
          .SetMetadata(144, "ksmith@brave.com",
                       "Shown when user visits a site for the first time after "
                       "the Shields UI was moved to Page Info. Educates users "
                       "about the new location.")));

  // IPH offering to turn on duplicate tab highlighting, anchored to a duplicate
  // tab. The body text names the tab context menu item that closes duplicates,
  // passed in when the promo is shown.
  registry.RegisterFeature(std::move(
      FeaturePromoSpecification::CreateForCustomAction(
          feature_engagement::kIPHBraveDuplicateTabHighlightFeature,
          kTabElementId, IDS_BRAVE_DUPLICATE_TAB_HIGHLIGHT_IPH_BODY,
          IDS_BRAVE_DUPLICATE_TAB_HIGHLIGHT_IPH_TURN_ON,
          base::BindRepeating(
              [](const user_education::UserEducationContextPtr& context,
                 user_education::FeaturePromoHandle promo_handle) {
                auto* browser_context =
                    context->AsA<BrowserUserEducationContext>();
                if (!browser_context) {
                  return;
                }
                brave_tabs::EnableDuplicateTabHighlight(
                    browser_context->GetBrowserView().browser());
              }))
          .SetBubbleTitleText(IDS_BRAVE_DUPLICATE_TAB_HIGHLIGHT_IPH_TITLE)
          .SetCustomActionIsDefault(true)
          .SetCustomActionDismissText(IDS_NO_THANKS)
          .SetAnchorElementFilter(base::BindRepeating(
              &brave_tabs::GetDuplicateTabHighlightPromoAnchor))
          .SetBubbleArrowCallback(base::BindRepeating(
              &brave_tabs::GetDuplicateTabHighlightPromoArrow))
          .SetMetadata(/*milestone=*/159, /*owner=*/"aguscr182@gmail.com",
                       "Shown the first time a tab opens or navigates to a "
                       "page that's already open in another tab. Offers to "
                       "turn on duplicate tab highlighting.")));
}

}  // namespace

// BRAVE_MAYBE_REGISTER_CHROME_FEATURE_PROMOS is patched near the beginning of
// MaybeRegisterChromeFeaturePromos, and allows us to register Brave-specific
// in-product help features. Patching is necessary because the token
// "MaybeRegisterChromeFeaturePromos" appears several times in the source file
// in different contexts.
#define BRAVE_MAYBE_REGISTER_CHROME_FEATURE_PROMOS \
  MaybeRegisterBraveFeaturePromos(registry, profile);

#include <chrome/browser/ui/views/user_education/browser_user_education_service.cc>

#undef BRAVE_MAYBE_REGISTER_CHROME_FEATURE_PROMOS
