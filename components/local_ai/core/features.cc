/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/local_ai/core/features.h"

namespace local_ai {

BASE_FEATURE(kBraveOnDeviceSpeechRecognition,
             base::FEATURE_DISABLED_BY_DEFAULT);

// Serves languages other than English with the multilingual model. Takes
// effect only with `kBraveOnDeviceSpeechRecognition` enabled.
BASE_FEATURE(kBraveOnDeviceSpeechMultilingual,
             base::FEATURE_DISABLED_BY_DEFAULT);

// Runs the EmbeddingGemma passage embedder on the GPU when the device has one,
// falling back to the CPU otherwise.
BASE_FEATURE(kBraveEmbeddingsGpuAcceleration,
             base::FEATURE_DISABLED_BY_DEFAULT);

}  // namespace local_ai
