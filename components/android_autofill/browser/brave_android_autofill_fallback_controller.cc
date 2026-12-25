/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/android_autofill/browser/brave_android_autofill_fallback_controller.h"

#include "brave/components/android_autofill/features.h"
#include "components/android_autofill/browser/android_autofill_provider.h"
#include "components/autofill/content/browser/content_autofill_driver.h"
#include "components/autofill/core/browser/form_structure.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"

namespace brave_autofill {

namespace {

// Returns `manager`'s AndroidAutofillProvider if the OS-fallback is active
// for its WebContents, or null otherwise.
autofill::AndroidAutofillProvider* GetFallbackProvider(
    autofill::AutofillManager& manager) {
  content::WebContents* web_contents =
      content::WebContents::FromRenderFrameHost(
          static_cast<autofill::ContentAutofillDriver&>(manager.driver())
              .render_frame_host());
  if (!web_contents ||
      !BraveAndroidAutofillFallbackController::FromWebContents(web_contents)) {
    return nullptr;
  }
  return autofill::AndroidAutofillProvider::FromWebContents(web_contents);
}

}  // namespace

void MaybeRelayAskForValuesToFillToPlatform(
    autofill::AutofillManager& manager,
    const autofill::FormData& form,
    const autofill::FieldGlobalId& field_id) {
  auto* provider = GetFallbackProvider(manager);
  if (!provider) {
    return;
  }
  const autofill::FormFieldData* field = form.FindFieldByGlobalId(field_id);
  if (!field) {
    return;
  }
  provider->OnAskForValuesToFill(
      &manager, form, *field,
      autofill::AutofillSuggestionTriggerSource::kUnspecified);
}

void MaybeRelayFormSubmittedToPlatform(
    autofill::AutofillManager& manager,
    const autofill::FormData& form,
    autofill::mojom::SubmissionSource source) {
  if (auto* provider = GetFallbackProvider(manager)) {
    provider->OnFormSubmitted(&manager, form, source);
  }
}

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

void BraveAndroidAutofillFallbackController::OnContentAutofillDriverCreated(
    autofill::ContentAutofillDriverFactory& factory,
    autofill::ContentAutofillDriver& driver) {
  // Observe the real manager directly -- no shadow manager needed now that
  // AndroidAutofillProvider accepts any AutofillManager.
  driver.GetAutofillManager().AddObserver(this);
}

void BraveAndroidAutofillFallbackController::OnAfterFocusOnFormField(
    autofill::AutofillManager& manager,
    autofill::FormGlobalId form,
    autofill::FieldGlobalId field) {
  auto* provider = autofill::AndroidAutofillProvider::FromWebContents(
      &GetWebContents());
  if (!provider) {
    return;
  }
  // The Observer hook only carries IDs; rebuild the FormData from the real
  // manager's cache, since OnFocusOnFormField() needs the full form/field.
  const autofill::FormStructure* form_structure =
      manager.FindCachedFormById(form);
  if (!form_structure || !form_structure->GetFieldById(field)) {
    return;
  }
  autofill::FormData form_data = form_structure->ToFormData();
  const autofill::FormFieldData* field_data =
      form_data.FindFieldByGlobalId(field);
  if (!field_data) {
    return;
  }
  provider->OnFocusOnFormField(&manager, form_data, *field_data);
}

void BraveAndroidAutofillFallbackController::OnFieldTypesDetermined(
    autofill::AutofillManager& manager,
    autofill::FormGlobalId form,
    autofill::AutofillManager::Observer::FieldTypeSource source,
    bool small_forms_were_parsed) {
  // Despite its name, AndroidAutofillProvider::OnServerPredictionsAvailable()
  // -> MaybeSendPrefillRequest() (which is what actually produces Android's
  // prefill-request bottom sheet) only parses the already-cached local
  // FormStructure as a password form; it has no real dependency on
  // server-sourced types. Don't restrict this to
  // FieldTypeSource::kAutofillServer/kAutofillAiModel: Brave ships
  // kAutofillServerCommunication disabled by default (a privacy choice,
  // unrelated to this feature and not something to flip for it), so that
  // source never fires for any manager in Brave. Relaying on every source,
  // including the local-heuristics-only one that always fires, gets the
  // same end-user-visible result without touching that setting.
  if (auto* provider = autofill::AndroidAutofillProvider::FromWebContents(
          &GetWebContents())) {
    provider->OnServerPredictionsAvailable(manager, form);
  }
}

void BraveAndroidAutofillFallbackController::OnAutofillManagerStateChanged(
    autofill::AutofillManager& manager,
    autofill::AutofillDriver::LifecycleState previous,
    autofill::AutofillDriver::LifecycleState new_state) {
  if (new_state != autofill::AutofillDriver::LifecycleState::kPendingReset) {
    return;
  }
  if (auto* provider = autofill::AndroidAutofillProvider::FromWebContents(
          &GetWebContents())) {
    provider->OnManagerResetOrDestroyed(&manager);
  }
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(BraveAndroidAutofillFallbackController);

}  // namespace brave_autofill
