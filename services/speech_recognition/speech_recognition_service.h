/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_SERVICES_SPEECH_RECOGNITION_SPEECH_RECOGNITION_SERVICE_H_
#define BRAVE_SERVICES_SPEECH_RECOGNITION_SPEECH_RECOGNITION_SERVICE_H_

#include <memory>

#include "brave/components/local_ai/core/on_device_speech_recognition_litert.mojom.h"
#include "brave/services/speech_recognition/litert_speech_recognition_context.h"
#include "brave/services/speech_recognition/nemotron_litert_engine.h"
#include "media/mojo/mojom/speech_recognition.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/receiver_set.h"

namespace speech_recognition {

// Runs Nemotron EN on LiteRT in a sandboxed utility process, for the clients
// of upstream's speech recognition service. All mojo calls and all inference
// run on the main thread of the process, so the recognizers use the model one
// at a time.
class SpeechRecognitionService
    : public local_ai::mojom::LitertSpeechRecognitionService {
 public:
  explicit SpeechRecognitionService(
      mojo::PendingReceiver<local_ai::mojom::LitertSpeechRecognitionService>
          receiver);
  SpeechRecognitionService(const SpeechRecognitionService&) = delete;
  SpeechRecognitionService& operator=(const SpeechRecognitionService&) = delete;
  ~SpeechRecognitionService() override;

  // local_ai::mojom::LitertSpeechRecognitionService:
  void Init(local_ai::mojom::LitertAsrModelFilesPtr files,
            uint32_t num_threads,
            InitCallback callback) override;
  void BindSpeechRecognitionContext(
      mojo::PendingReceiver<media::mojom::SpeechRecognitionContext> context)
      override;

 private:
  mojo::Receiver<local_ai::mojom::LitertSpeechRecognitionService> receiver_;
  std::unique_ptr<NemotronLitertModel> model_;
  // One context object serves every context pipe. Declared after model_,
  // which it reads.
  LitertSpeechRecognitionContext context_;
  mojo::ReceiverSet<media::mojom::SpeechRecognitionContext> contexts_;
};

}  // namespace speech_recognition

#endif  // BRAVE_SERVICES_SPEECH_RECOGNITION_SPEECH_RECOGNITION_SERVICE_H_
