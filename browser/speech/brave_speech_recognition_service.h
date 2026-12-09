/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_SPEECH_BRAVE_SPEECH_RECOGNITION_SERVICE_H_
#define BRAVE_BROWSER_SPEECH_BRAVE_SPEECH_RECOGNITION_SERVICE_H_

#include <vector>

#include "base/memory/weak_ptr.h"
#include "brave/components/local_ai/core/on_device_speech_recognition_litert.mojom.h"
#include "chrome/browser/speech/speech_recognition_service.h"
#include "media/mojo/mojom/speech_recognition.mojom.h"
#include "media/mojo/mojom/speech_recognition_service.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace base {
template <typename T>
class NoDestructor;
}  // namespace base

namespace speech {

// Starts the LiteRT speech recognition utility process on demand and binds
// speech recognition contexts to it. One process and one loaded model serve
// every profile. The process ends after it has had no context for
// kIdleTimeout.
class LitertSpeechRecognitionLauncher {
 public:
  static LitertSpeechRecognitionLauncher* Get();

  LitertSpeechRecognitionLauncher(const LitertSpeechRecognitionLauncher&) =
      delete;
  LitertSpeechRecognitionLauncher& operator=(
      const LitertSpeechRecognitionLauncher&) = delete;

  void BindSpeechRecognitionContext(
      mojo::PendingReceiver<media::mojom::SpeechRecognitionContext> receiver);

 private:
  friend base::NoDestructor<LitertSpeechRecognitionLauncher>;

  enum class State {
    kIdle,
    // The process is up, and the model files are opening or loading.
    kLoading,
    kReady,
  };

  LitertSpeechRecognitionLauncher();
  ~LitertSpeechRecognitionLauncher();

  void Launch();
  void OnFilesOpened(local_ai::mojom::LitertAsrModelFilesPtr files);
  void OnInit(bool success);
  // Stops the process and drops the contexts that wait for it, which their
  // clients read as a recognition error.
  void Stop();

  State state_ = State::kIdle;
  mojo::Remote<local_ai::mojom::LitertSpeechRecognitionService> service_;
  std::vector<mojo::PendingReceiver<media::mojom::SpeechRecognitionContext>>
      pending_contexts_;
  base::WeakPtrFactory<LitertSpeechRecognitionLauncher> weak_factory_{this};
};

// The SpeechRecognitionService of a profile while the LiteRT prototype is on.
// It replaces ChromeSpeechRecognitionService, which would start SODA.
// Upstream's Web Speech engine and Live Caption bind their contexts through it.
class BraveSpeechRecognitionService : public SpeechRecognitionService {
 public:
  BraveSpeechRecognitionService();
  BraveSpeechRecognitionService(const BraveSpeechRecognitionService&) = delete;
  BraveSpeechRecognitionService& operator=(
      const BraveSpeechRecognitionService&) = delete;
  ~BraveSpeechRecognitionService() override;

  // SpeechRecognitionService:
  void BindSpeechRecognitionContext(
      mojo::PendingReceiver<media::mojom::SpeechRecognitionContext> receiver)
      override;
  // ChromeOS only upstream. Dropping the receiver reports no support.
  void BindAudioSourceSpeechRecognitionContext(
      mojo::PendingReceiver<media::mojom::AudioSourceSpeechRecognitionContext>
          receiver) override;
};

}  // namespace speech

#endif  // BRAVE_BROWSER_SPEECH_BRAVE_SPEECH_RECOGNITION_SERVICE_H_
