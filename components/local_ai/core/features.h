/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_LOCAL_AI_CORE_FEATURES_H_
#define BRAVE_COMPONENTS_LOCAL_AI_CORE_FEATURES_H_

#include "base/component_export.h"
#include "base/feature_list.h"

namespace base {
class FilePath;
}  // namespace base

namespace local_ai {

COMPONENT_EXPORT(LOCAL_AI_FEATURES)
BASE_DECLARE_FEATURE(kBraveOnDeviceSpeechRecognition);

COMPONENT_EXPORT(LOCAL_AI_FEATURES)
BASE_DECLARE_FEATURE(kBraveOnDeviceSpeechMultilingual);

// Prototype: on-device speech recognition runs natively on LiteRT, through
// upstream's speech recognition service clients, when the command line names
// the model folder with --brave-asr-litert-model-dir. The folder holds
// mel.tflite, pre.tflite, conformer.tflite, decoder.tflite and tokens.txt,
// and prompts.json for the multilingual model.
COMPONENT_EXPORT(LOCAL_AI_FEATURES)
base::FilePath GetOnDeviceSpeechLitertModelDir();

COMPONENT_EXPORT(LOCAL_AI_FEATURES)
bool IsOnDeviceSpeechLitertEnabled();

}  // namespace local_ai

#endif  // BRAVE_COMPONENTS_LOCAL_AI_CORE_FEATURES_H_
