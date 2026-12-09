/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/services/speech_recognition/speech_recognition_service.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"

namespace speech_recognition {

SpeechRecognitionService::SpeechRecognitionService(
    mojo::PendingReceiver<local_ai::mojom::LitertSpeechRecognitionService>
        receiver)
    : receiver_(this, std::move(receiver)),
      context_(base::BindRepeating(
          [](SpeechRecognitionService* service) {
            return service->model_.get();
          },
          // Unretained: context_ is a member, so it cannot outlive `this`.
          base::Unretained(this))) {}

SpeechRecognitionService::~SpeechRecognitionService() = default;

void SpeechRecognitionService::Init(
    local_ai::mojom::LitertAsrModelFilesPtr files,
    uint32_t num_threads,
    InitCallback callback) {
  if (model_) {
    std::move(callback).Run(true);
    return;
  }
  NemotronLitertModel::Files model_files;
  model_files.mel = std::move(files->mel);
  model_files.pre = std::move(files->pre);
  model_files.conformer = std::move(files->conformer);
  model_files.decoder = std::move(files->decoder);
  model_files.tokens = std::move(files->tokens);
  // Not valid for a model without prompts.
  model_files.prompts = std::move(files->prompts);
  model_ = NemotronLitertModel::Create(
      std::move(model_files), std::clamp(static_cast<int>(num_threads), 1, 16));
  std::move(callback).Run(!!model_);
}

void SpeechRecognitionService::BindSpeechRecognitionContext(
    mojo::PendingReceiver<media::mojom::SpeechRecognitionContext> context) {
  contexts_.Add(&context_, std::move(context));
}

}  // namespace speech_recognition
