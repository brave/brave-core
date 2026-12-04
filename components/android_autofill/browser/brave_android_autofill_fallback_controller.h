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
// This must be called from BrowserAutofillManager::OnAskForValuesToFillImpl(),
// i.e. the same point AndroidAutofillManager::OnAskForValuesToFillImpl()
// relays it in platform-autofill mode: strictly *after* AutofillManager has
// notified its Observer::OnBeforeAskForValuesToFill() observers. Relaying any
// earlier (e.g. from an observer of that same event) starts the provider's
// session -- setting its `has_used_cached_form_` -- before
// TouchToFillKeyboardSuppressor gets to evaluate IntendsToShowBottomSheet(),
// which requires `!has_used_cached_form_`. That suppresses nothing, so the
// keyboard wins the race and the platform shows inline keyboard suggestions
// instead of its bottom sheet.
void MaybeRelayAskForValuesToFillToPlatform(
    autofill::AutofillManager& manager,
    const autofill::FormData& form,
    const autofill::FieldGlobalId& field_id);

// Lets the OS/platform autofill service also be offered as a fill
// suggestion source while Brave's local (built-in) password manager is the
// active AutofillManager for a WebContents, instead of the usual
// local-XOR-platform exclusivity. The local manager remains the system of
// record for saving.
//
// Unlike an earlier version of this class, this does not run a parallel
// "shadow" AndroidAutofillManager: AndroidAutofillProvider/AndroidAutofillManager
// were widened (see the autofill_manager.h.yaml / android_autofill_*.yaml
// plaster files) to accept any AutofillManager, so this simply relays the
// real manager's own AutofillManager::Observer events into
// AndroidAutofillProvider directly. This gets full behavioral parity with
// Chrome's platform-autofill mode "for free" -- including the Android U+
// prefill-request bottom sheet (via OnFieldTypesDetermined ->
// OnServerPredictionsAvailable), which the shadow-manager version never saw
// because it never received OnFormsSeen/crowdsourced predictions -- instead
// of needing to keep adding forwards for every event one at a time.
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
