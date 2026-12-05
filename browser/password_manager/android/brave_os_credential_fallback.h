/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_PASSWORD_MANAGER_ANDROID_BRAVE_OS_CREDENTIAL_FALLBACK_H_
#define BRAVE_BROWSER_PASSWORD_MANAGER_ANDROID_BRAVE_OS_CREDENTIAL_FALLBACK_H_

#include "base/memory/weak_ptr.h"

namespace autofill {
struct PasswordSuggestionRequest;
}  // namespace autofill

namespace password_manager {
class ContentPasswordManagerDriver;
}  // namespace password_manager

namespace brave_password_manager {

// Asks the Android Autofill Framework (which surfaces Google Password
// Manager and any other registered autofill service) to fill `request`'s
// field, for use when Brave's own password manager has no saved credential
// for the focused login form. This drives the same AutofillProvider entry
// point (AutofillProvider::OnAskForValuesToFill) that AndroidAutofillManager
// uses when a tab is in platform-autofill mode, so a credential it returns
// is applied via BrowserAutofillManager::ApplyPlatformAutofillFill without
// switching the tab away from Brave's own autofill manager.
//
// Returns true if it asked the platform (the normal keyboard-accessory
// suggestion UI should then be skipped for this request); false if the
// caller should show that UI immediately (feature disabled, or no way to
// reach the platform for this request).
bool MaybeShowOsCredentialFallback(
    base::WeakPtr<password_manager::ContentPasswordManagerDriver> driver,
    const autofill::PasswordSuggestionRequest& request);

}  // namespace brave_password_manager

#endif  // BRAVE_BROWSER_PASSWORD_MANAGER_ANDROID_BRAVE_OS_CREDENTIAL_FALLBACK_H_
