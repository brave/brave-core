/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include <string>

#include "base/memory/raw_ptr.h"
#include "base/strings/escape.h"
#include "brave/components/constants/pref_names.h"
#include "components/external_intents/android/jni_headers/InterceptNavigationDelegateImpl_jni.h"
#include "components/navigation_interception/intercept_navigation_delegate.h"
#include "components/navigation_interception/intercept_navigation_throttle.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

#define JNI_InterceptNavigationDelegateImpl_AssociateWithWebContents        \
  JNI_InterceptNavigationDelegateImpl_AssociateWithWebContents_ChromiumImpl \
      [[maybe_unused]]
// Suppress DEFINE_JNI in included file - we call it ourselves at the end
#pragma push_macro("DEFINE_JNI")
#undef DEFINE_JNI
#define DEFINE_JNI(...)
#include <components/external_intents/android/intercept_navigation_delegate_impl.cc>
#undef DEFINE_JNI
#pragma pop_macro("DEFINE_JNI")
#undef JNI_InterceptNavigationDelegateImpl_AssociateWithWebContents

namespace external_intents {
namespace {

using navigation_interception::InterceptNavigationDelegate;
using navigation_interception::InterceptNavigationThrottle;

class BraveInterceptNavigationDelegate : public InterceptNavigationDelegate {
 public:
  BraveInterceptNavigationDelegate(
      JNIEnv* env,
      jni_zero::JavaRef<JInterceptNavigationDelegate> jdelegate,
      PrefService* pref_service)
      : InterceptNavigationDelegate(env, jdelegate) {
    pref_service_ = pref_service;
  }

  void ShouldIgnoreNavigation(
      content::NavigationHandle* navigation_handle,
      bool should_run_async,
      InterceptNavigationThrottle::ResultCallback result_callback) override {
    if (ShouldPlayVideoInBrowser(GURL(base::EscapeExternalHandlerValue(
            navigation_handle->GetURL().spec())))) {
      std::move(result_callback).Run(false);
      return;
    }

    return InterceptNavigationDelegate::ShouldIgnoreNavigation(
        navigation_handle, should_run_async, std::move(result_callback));
  }

 private:
  bool ShouldPlayVideoInBrowser(const GURL& url) {
    if (!pref_service_ ||
        !pref_service_->GetBoolean(kPlayYTVideoInBrowserEnabled)) {
      return false;
    }

    if (url.host().find("youtube.com") != std::string::npos ||
        url.host().find("youtu.be") != std::string::npos) {
      return true;
    }

    return false;
  }

  raw_ptr<PrefService> pref_service_ = nullptr;
};

}  // namespace

static void JNI_InterceptNavigationDelegateImpl_AssociateWithWebContents(
    JNIEnv* env,
    jni_zero::JavaRef<JInterceptNavigationDelegateImpl> jdelegate,
    jni_zero::JavaRef<JWebContents> jweb_contents) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  content::WebContents* web_contents =
      content::WebContents::FromJavaWebContents(jweb_contents);
  InterceptNavigationDelegate::Associate(
      web_contents,
      std::make_unique<BraveInterceptNavigationDelegate>(
          env, jdelegate.As<JInterceptNavigationDelegate>(),
          user_prefs::UserPrefs::Get(web_contents->GetBrowserContext())));
}

}  // namespace external_intents

DEFINE_JNI(InterceptNavigationDelegateImpl)
