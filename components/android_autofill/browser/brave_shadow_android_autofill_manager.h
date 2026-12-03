/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_ANDROID_AUTOFILL_BROWSER_BRAVE_SHADOW_ANDROID_AUTOFILL_MANAGER_H_
#define BRAVE_COMPONENTS_ANDROID_AUTOFILL_BROWSER_BRAVE_SHADOW_ANDROID_AUTOFILL_MANAGER_H_

#include "components/android_autofill/browser/android_autofill_manager.h"

namespace autofill {
class AutofillDriver;
}

namespace brave_autofill {

// An AndroidAutofillManager that is never installed as an AutofillDriver's
// owned manager. BraveAndroidAutofillFallbackController feeds it the same
// renderer events the real (local) AutofillManager receives, so it drives
// AutofillProvider/the OS autofill service in parallel without disturbing
// the real manager's role as system of record.
//
// TODO(crbug.com/TODO): AndroidAutofillManager::StartNewLoggingSession() and
// GetEventFormLoggers() are private and non-virtual, so this subclass cannot
// suppress them. Until a follow-up makes them overridable, running this
// shadow manager causes it to also log to the Autofill.FunnelAndKeyMetrics.*
// histograms that were previously emitted only in platform-autofill mode.
// Acceptable for the initial de-risking milestone; must be fixed before wider
// rollout.
class BraveShadowAndroidAutofillManager : public autofill::AndroidAutofillManager {
 public:
  using AndroidAutofillManager::AndroidAutofillManager;

  BraveShadowAndroidAutofillManager(const BraveShadowAndroidAutofillManager&) =
      delete;
  BraveShadowAndroidAutofillManager& operator=(
      const BraveShadowAndroidAutofillManager&) = delete;

  // AndroidAutofillManager::Reset() is protected; expose it so the fallback
  // controller can clear this shadow manager's form cache when the real
  // manager it mirrors is reset (e.g. on navigation).
  void ResetForDriverLifecycleChange() { Reset(); }
};

}  // namespace brave_autofill

#endif  // BRAVE_COMPONENTS_ANDROID_AUTOFILL_BROWSER_BRAVE_SHADOW_ANDROID_AUTOFILL_MANAGER_H_
