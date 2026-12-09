/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/speech/speech_recognition_service_factory.h"

#include "brave/components/local_ai/buildflags/buildflags.h"
#include "components/keyed_service/core/keyed_service.h"

#if BUILDFLAG(ENABLE_LOCAL_AI)
namespace speech {
// Forward declared to avoid adding a compile-time dependency.
// Implementation is provided by //brave/browser/speech:chromium_impl. Returns
// null when Brave does not serve speech recognition for `context`.
std::unique_ptr<KeyedService> MaybeCreateBraveSpeechRecognitionService(
    content::BrowserContext* context);
}  // namespace speech
#endif

// Include to prevent redefining BuildServiceInstanceForBrowserContext
#include "chrome/browser/optimization_guide/optimization_guide_keyed_service_factory.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"

#define BuildServiceInstanceForBrowserContext \
  BuildServiceInstanceForBrowserContext_ChromiumImpl
#include <chrome/browser/speech/speech_recognition_service_factory.cc>
#undef BuildServiceInstanceForBrowserContext

std::unique_ptr<KeyedService>
SpeechRecognitionServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
#if BUILDFLAG(ENABLE_LOCAL_AI)
  if (auto service =
          speech::MaybeCreateBraveSpeechRecognitionService(context)) {
    return service;
  }
#endif
  return BuildServiceInstanceForBrowserContext_ChromiumImpl(context);
}
