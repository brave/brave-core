/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Implements the hook that the chromium_src override of
// `chrome/browser/speech/speech_recognition_service_factory.cc` forward
// declares.

#include <memory>

#include "brave/browser/speech/brave_speech_recognition_service.h"
#include "brave/components/local_ai/core/features.h"
#include "components/keyed_service/core/keyed_service.h"

namespace content {
class BrowserContext;
}  // namespace content

namespace speech {

std::unique_ptr<KeyedService> MaybeCreateBraveSpeechRecognitionService(
    content::BrowserContext* context) {
  if (!local_ai::IsOnDeviceSpeechLitertEnabled()) {
    return nullptr;
  }
  return std::make_unique<BraveSpeechRecognitionService>();
}

}  // namespace speech
