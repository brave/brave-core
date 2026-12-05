/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/password_manager/android/brave_os_credential_fallback.h"

#include "base/feature_list.h"
#include "base/logging.h"
#include "brave/browser/brave_browser_features.h"
#include "chrome/browser/android/tab_android.h"
#include "components/android_autofill/browser/autofill_provider.h"
#include "components/autofill/content/browser/content_autofill_driver.h"
#include "components/autofill/core/common/form_data.h"
#include "components/autofill/core/common/password_form_fill_data.h"
#include "components/password_manager/content/browser/content_password_manager_driver.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"

namespace brave_password_manager {

bool MaybeShowOsCredentialFallback(
    base::WeakPtr<password_manager::ContentPasswordManagerDriver> driver,
    const autofill::PasswordSuggestionRequest& request) {
  // TODO(crbug.com/TODO): Remove once verified working on-device.
  LOG(ERROR) << "BraveOsCredentialFallback: hook reached";
  if (!base::FeatureList::IsEnabled(features::kBraveOsCredentialFallback)) {
    LOG(ERROR) << "BraveOsCredentialFallback: feature disabled";
    return false;
  }
  if (!driver) {
    LOG(ERROR) << "BraveOsCredentialFallback: driver gone";
    return false;
  }
  content::RenderFrameHost* render_frame_host = driver->render_frame_host();
  content::WebContents* web_contents =
      content::WebContents::FromRenderFrameHost(render_frame_host);
  if (!web_contents) {
    LOG(ERROR) << "BraveOsCredentialFallback: no web_contents";
    return false;
  }
  autofill::ContentAutofillDriver* autofill_driver =
      autofill::ContentAutofillDriver::GetForRenderFrameHost(
          render_frame_host);
  if (!autofill_driver) {
    LOG(ERROR) << "BraveOsCredentialFallback: no autofill_driver";
    return false;
  }
  const autofill::FormFieldData* field =
      request.form_data.FindFieldByGlobalId(request.field.element_id);
  if (!field) {
    LOG(ERROR) << "BraveOsCredentialFallback: field not found in form_data";
    return false;
  }
  TabAndroid* tab = TabAndroid::FromWebContents(web_contents);
  if (!tab) {
    LOG(ERROR) << "BraveOsCredentialFallback: no TabAndroid";
    return false;
  }

  // Lazily create an AutofillProvider for this tab if one doesn't already
  // exist (e.g. from platform-autofill mode). This is a no-op the normal
  // "Autofill settings" toggle already covers.
  tab->EnsureAutofillProviderForOsCredentialFallback();

  autofill::AutofillProvider* provider =
      autofill::AutofillProvider::FromWebContents(web_contents);
  if (!provider) {
    LOG(ERROR) << "BraveOsCredentialFallback: no AutofillProvider after "
                  "EnsureAutofillProviderForOsCredentialFallback";
    return false;
  }

  LOG(ERROR) << "BraveOsCredentialFallback: calling OnAskForValuesToFill";
  // Drives the same entry point AndroidAutofillManager uses on every focus
  // event in platform-autofill mode. If the platform has a credential, it
  // comes back through BrowserAutofillManager::ApplyPlatformAutofillFill.
  provider->OnAskForValuesToFill(&autofill_driver->GetAutofillManager(),
                                 request.form_data, *field,
                                 request.field.trigger_source);
  return true;
}

}  // namespace brave_password_manager
