/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/android_autofill/browser/brave_android_autofill_fallback_controller.h"

#include <utility>

#include "brave/components/android_autofill/browser/brave_shadow_android_autofill_manager.h"
#include "brave/components/android_autofill/features.h"
#include "components/autofill/content/browser/content_autofill_driver.h"
#include "components/autofill/core/browser/form_structure.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"
#include "ui/gfx/geometry/rect.h"

namespace brave_autofill {

// static
void BraveAndroidAutofillFallbackController::MaybeCreateForWebContents(
    content::WebContents* web_contents) {
  if (FromWebContents(web_contents)) {
    return;
  }
  PrefService* prefs =
      user_prefs::UserPrefs::Get(web_contents->GetBrowserContext());
  if (!prefs ||
      !features::IsAndroidAutofillOsFallbackEnabledForProfile(*prefs)) {
    return;
  }
  CreateForWebContents(web_contents);
}

BraveAndroidAutofillFallbackController::BraveAndroidAutofillFallbackController(
    content::WebContents* web_contents)
    : content::WebContentsUserData<BraveAndroidAutofillFallbackController>(
          *web_contents) {
  if (auto* factory =
          autofill::ContentAutofillDriverFactory::FromWebContents(
              web_contents)) {
    factory->AddObserver(this);
  }
}

BraveAndroidAutofillFallbackController::
    ~BraveAndroidAutofillFallbackController() = default;

void BraveAndroidAutofillFallbackController::
    OnContentAutofillDriverFactoryDestroyed(
        autofill::ContentAutofillDriverFactory& factory) {
  // Drop every shadow manager now rather than waiting for this
  // WebContentsUserData to be torn down with the WebContents.
  shadow_managers_.clear();
}

void BraveAndroidAutofillFallbackController::OnContentAutofillDriverCreated(
    autofill::ContentAutofillDriverFactory& factory,
    autofill::ContentAutofillDriver& driver) {
  // Mirror the driver's real manager, never installing the shadow manager as
  // any driver's owned manager. `driver` outlives the shadow manager: it is
  // only erased below in response to the driver's own kPendingDeletion
  // notification.
  shadow_managers_[&driver] =
      std::make_unique<BraveShadowAndroidAutofillManager>(&driver);
  driver.GetAutofillManager().AddObserver(this);
}

void BraveAndroidAutofillFallbackController::
    OnContentAutofillDriverStateChanged(
        autofill::ContentAutofillDriverFactory& factory,
        autofill::ContentAutofillDriver& driver,
        autofill::AutofillDriver::LifecycleState old_state,
        autofill::AutofillDriver::LifecycleState new_state) {
  if (new_state == autofill::AutofillDriver::LifecycleState::kPendingDeletion) {
    shadow_managers_.erase(&driver);
  }
}

void BraveAndroidAutofillFallbackController::OnBeforeAskForValuesToFill(
    autofill::AutofillManager& manager,
    autofill::FormGlobalId form,
    autofill::FieldGlobalId field,
    const autofill::FormData& form_data) {
  auto it = shadow_managers_.find(&manager.driver());
  if (it == shadow_managers_.end()) {
    return;
  }
  // Forward unconditionally, with placeholder caret bounds/trigger
  // source/password request: the OS decides for itself, independently of
  // the local manager, whether it has a matching credential once notified.
  it->second->OnAskForValuesToFill(
      form_data, field, gfx::Rect(),
      autofill::AutofillSuggestionTriggerSource::kUnspecified,
      /*password_request=*/std::nullopt,
      autofill::AutofillManager::RendererEventPassKey());
}

void BraveAndroidAutofillFallbackController::OnAfterFocusOnFormField(
    autofill::AutofillManager& manager,
    autofill::FormGlobalId form,
    autofill::FieldGlobalId field) {
  auto it = shadow_managers_.find(&manager.driver());
  if (it == shadow_managers_.end()) {
    return;
  }
  // The Observer hook only carries IDs; rebuild the FormData from the real
  // manager's cache, since OnFocusOnFormField() needs the full form.
  const autofill::FormStructure* form_structure =
      manager.FindCachedFormById(form);
  if (!form_structure) {
    return;
  }
  it->second->OnFocusOnFormField(
      form_structure->ToFormData(), field,
      autofill::AutofillManager::RendererEventPassKey());
}

void BraveAndroidAutofillFallbackController::OnAutofillManagerStateChanged(
    autofill::AutofillManager& manager,
    autofill::AutofillDriver::LifecycleState previous,
    autofill::AutofillDriver::LifecycleState new_state) {
  if (new_state != autofill::AutofillDriver::LifecycleState::kPendingReset) {
    return;
  }
  auto it = shadow_managers_.find(&manager.driver());
  if (it != shadow_managers_.end()) {
    it->second->ResetForDriverLifecycleChange();
  }
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(BraveAndroidAutofillFallbackController);

}  // namespace brave_autofill
