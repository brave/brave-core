/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_ANDROID_AUTOFILL_BROWSER_BRAVE_ANDROID_AUTOFILL_FALLBACK_CONTROLLER_H_
#define BRAVE_COMPONENTS_ANDROID_AUTOFILL_BROWSER_BRAVE_ANDROID_AUTOFILL_FALLBACK_CONTROLLER_H_

#include "components/autofill/content/browser/content_autofill_driver_factory.h"
#include "components/autofill/core/browser/foundations/autofill_manager.h"
#include "content/public/browser/web_contents_user_data.h"

namespace content {
class WebContents;
}

namespace brave_autofill {

// Relays an ask-for-values-to-fill event to the platform autofill service,
// if the OS-fallback is active for `manager`'s WebContents. No-op otherwise.
//
// Must be called from BrowserAutofillManager::OnAskForValuesToFillImpl() --
// strictly *after* AutofillManager has notified Observer::
// OnBeforeAskForValuesToFill() -- not from an observer of that same event.
// Relaying earlier would start the provider's session (setting
// `has_used_cached_form_`) before TouchToFillKeyboardSuppressor evaluates
// IntendsToShowBottomSheet() (which requires `!has_used_cached_form_`), so
// the keyboard would win the race instead of the bottom sheet.
void MaybeRelayAskForValuesToFillToPlatform(
    autofill::AutofillManager& manager,
    const autofill::FormData& form,
    const autofill::FieldGlobalId& field_id);

// Relays a form-submission event to the platform autofill service, if the
// OS-fallback is active for `manager`'s WebContents. No-op otherwise.
//
// Must be called from BrowserAutofillManager::OnFormSubmittedImpl(), the
// same point AndroidAutofillManager::OnFormSubmittedImpl() relays it in
// platform-autofill mode: without this, the OS fallback session never learns
// a form was submitted, so its own save-password prompt never fires.
void MaybeRelayFormSubmittedToPlatform(
    autofill::AutofillManager& manager,
    const autofill::FormData& form,
    autofill::mojom::SubmissionSource source);

// Lets the OS/platform autofill service also be offered as a fill
// suggestion source while Brave's local (built-in) password manager is the
// active AutofillManager for a WebContents, instead of the usual
// local-XOR-platform exclusivity. The local manager remains the system of
// record for saving.
//
// Rather than running a parallel "shadow" AndroidAutofillManager,
// AndroidAutofillProvider/AndroidAutofillManager were widened (see the
// autofill_manager.h.yaml / android_autofill_*.yaml plaster files) to accept
// any AutofillManager, so this relays the real manager's own
// AutofillManager::Observer events into AndroidAutofillProvider directly.
class BraveAndroidAutofillFallbackController
    : public content::WebContentsUserData<
          BraveAndroidAutofillFallbackController>,
      public autofill::ContentAutofillDriverFactory::Observer,
      public autofill::AutofillManager::Observer {
 public:
  // Creates the controller for `web_contents` if the feature and pref allow
  // it and one doesn't already exist. No-op otherwise.
  static void MaybeCreateForWebContents(content::WebContents* web_contents);

  BraveAndroidAutofillFallbackController(
      const BraveAndroidAutofillFallbackController&) = delete;
  BraveAndroidAutofillFallbackController& operator=(
      const BraveAndroidAutofillFallbackController&) = delete;
  ~BraveAndroidAutofillFallbackController() override;

  // autofill::ContentAutofillDriverFactory::Observer:
  void OnContentAutofillDriverCreated(
      autofill::ContentAutofillDriverFactory& factory,
      autofill::ContentAutofillDriver& driver) override;

  // autofill::AutofillManager::Observer:
  void OnAfterFocusOnFormField(autofill::AutofillManager& manager,
                               autofill::FormGlobalId form,
                               autofill::FieldGlobalId field) override;
  void OnFieldTypesDetermined(
      autofill::AutofillManager& manager,
      autofill::FormGlobalId form,
      autofill::AutofillManager::Observer::FieldTypeSource source,
      bool small_forms_were_parsed) override;
  void OnAutofillManagerStateChanged(
      autofill::AutofillManager& manager,
      autofill::AutofillDriver::LifecycleState previous,
      autofill::AutofillDriver::LifecycleState new_state) override;

 private:
  friend class content::WebContentsUserData<
      BraveAndroidAutofillFallbackController>;

  explicit BraveAndroidAutofillFallbackController(
      content::WebContents* web_contents);

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace brave_autofill

#endif  // BRAVE_COMPONENTS_ANDROID_AUTOFILL_BROWSER_BRAVE_ANDROID_AUTOFILL_FALLBACK_CONTROLLER_H_
