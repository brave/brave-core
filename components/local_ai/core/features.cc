/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/local_ai/core/features.h"

#include "base/command_line.h"
#include "base/files/file_path.h"

namespace local_ai {

BASE_FEATURE(kBraveOnDeviceSpeechRecognition,
             base::FEATURE_DISABLED_BY_DEFAULT);

// Serves languages other than English with the multilingual model. Takes
// effect only with `kBraveOnDeviceSpeechRecognition` enabled.
BASE_FEATURE(kBraveOnDeviceSpeechMultilingual,
             base::FEATURE_DISABLED_BY_DEFAULT);

base::FilePath GetOnDeviceSpeechLitertModelDir() {
  return base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
      "brave-asr-litert-model-dir");
}

bool IsOnDeviceSpeechLitertEnabled() {
  return !GetOnDeviceSpeechLitertModelDir().empty();
}

}  // namespace local_ai
