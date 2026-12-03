/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_ANDROID_AUTOFILL_BROWSER_BRAVE_ANDROID_AUTOFILL_FALLBACK_CONTROLLER_H_
#define BRAVE_COMPONENTS_ANDROID_AUTOFILL_BROWSER_BRAVE_ANDROID_AUTOFILL_FALLBACK_CONTROLLER_H_

#include <map>
#include <memory>

#include "base/containers/span.h"
#include "components/autofill/content/browser/content_autofill_driver_factory.h"
#include "components/autofill/core/browser/foundations/autofill_manager.h"
#include "content/public/browser/web_contents_user_data.h"

namespace content {
class WebContents;
}

namespace brave_autofill {

class BraveShadowAndroidAutofillManager;

// Lets the OS/platform autofill service also be offered as a fill
// suggestion source while Brave's local (built-in) password manager is the
// active AutofillManager for a WebContents, instead of the usual
// local-XOR-platform exclusivity. The local manager remains the system of
// record for saving.
//
// It mirrors the real AutofillManager's renderer-triggered events into a
// per-driver "shadow" AndroidAutofillManager (never installed as any
// AutofillDriver's owned manager) that drives the existing
// AutofillProvider/Java pipeline the same way platform-autofill mode does.
// See the design notes in the PR description for the full call sequence.
//
// When the real manager finishes an ask-for-values-to-fill cycle without
// having shown any local suggestion, this additionally force-requests the
// platform autofill service's own suggestion for that field (the same action
// the existing long-press "Autofill" text-selection menu already triggers).
//
// AndroidFormEventLogger metric deduplication is not yet implemented (see
// BraveShadowAndroidAutofillManager) -- a known follow-up, not a PoC blocker.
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
  void OnContentAutofillDriverFactoryDestroyed(
      autofill::ContentAutofillDriverFactory& factory) override;
  void OnContentAutofillDriverCreated(
      autofill::ContentAutofillDriverFactory& factory,
      autofill::ContentAutofillDriver& driver) override;
  void OnContentAutofillDriverStateChanged(
      autofill::ContentAutofillDriverFactory& factory,
      autofill::ContentAutofillDriver& driver,
      autofill::AutofillDriver::LifecycleState old_state,
      autofill::AutofillDriver::LifecycleState new_state) override;

  // autofill::AutofillManager::Observer:
  void OnBeforeAskForValuesToFill(autofill::AutofillManager& manager,
                                  autofill::FormGlobalId form,
                                  autofill::FieldGlobalId field,
                                  const autofill::FormData& form_data) override;
  void OnAfterAskForValuesToFill(autofill::AutofillManager& manager,
                                 autofill::FormGlobalId form,
                                 autofill::FieldGlobalId field) override;
  void OnSuggestionsShown(autofill::AutofillManager& manager,
                          base::span<const autofill::Suggestion> suggestions)
      override;
  void OnAfterFocusOnFormField(autofill::AutofillManager& manager,
                               autofill::FormGlobalId form,
                               autofill::FieldGlobalId field) override;
  void OnAutofillManagerStateChanged(
      autofill::AutofillManager& manager,
      autofill::AutofillDriver::LifecycleState previous,
      autofill::AutofillDriver::LifecycleState new_state) override;

 private:
  friend class content::WebContentsUserData<
      BraveAndroidAutofillFallbackController>;

  explicit BraveAndroidAutofillFallbackController(
      content::WebContents* web_contents);

  // Per-driver state, keyed by the real AutofillDriver the shadow manager
  // mirrors, so it can be found again from the AutofillDriver passed to
  // OnContentAutofillDriverStateChanged.
  struct DriverState {
    DriverState();
    ~DriverState();
    DriverState(DriverState&&);
    DriverState& operator=(DriverState&&);

    std::unique_ptr<BraveShadowAndroidAutofillManager> shadow_manager;
    // Whether a local Autofill suggestion was shown for the current
    // OnAskForValuesToFill cycle. Reset in OnBeforeAskForValuesToFill, set in
    // OnSuggestionsShown, checked in OnAfterAskForValuesToFill to decide
    // whether to force-request the platform autofill service's suggestion.
    bool had_local_suggestion = false;
  };
  std::map<autofill::AutofillDriver*, DriverState> driver_states_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace brave_autofill

#endif  // BRAVE_COMPONENTS_ANDROID_AUTOFILL_BROWSER_BRAVE_ANDROID_AUTOFILL_FALLBACK_CONTROLLER_H_
