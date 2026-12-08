/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_SPEECH_ON_DEVICE_SPEECH_SYNTHESIS_ONNX_CONTROLLER_H_
#define BRAVE_BROWSER_SPEECH_ON_DEVICE_SPEECH_SYNTHESIS_ONNX_CONTROLLER_H_

#include <memory>
#include <string>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "brave/components/background_web_contents/core/background_web_contents.h"
#include "brave/components/local_ai/core/on_device_speech_synthesis.mojom.h"
#include "brave/components/local_ai/core/on_device_speech_synthesis_worker.mojom.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace base {
template <typename T>
class NoDestructor;
}  // namespace base

namespace speech_synthesis {
class SilentAudioOutput;
}  // namespace speech_synthesis

namespace speech {

// Prototype. The on-device voices of an ONNX export of PocketTTS
// (--brave-tts-onnx-dir), next to the LiteRT voices of
// OnDeviceSpeechSynthesisController. The model runs with ONNX Runtime Web
// (Wasm) in the hidden page chrome-untrusted://on-device-speech-synthesis-
// worker/, as the speech recognition worker does. The page sends the audio;
// the browser plays it with UtterancePlayer and sends the events.
//
// The voice list needs no model. The worker page starts with the first
// utterance, and stops after the idle time (--brave-tts-idle-seconds, 60 s by
// default), so the model takes memory only while it is in use.
//
// The model folder (brave-experiments/brave-brain TTS/PocketTTS):
//   onnx_models/text_conditioner.onnx (+ .onnx.data), flow_net.onnx
//   (+ .onnx.data), flow_lm_transformer.onnx, mimi_decoder.onnx and
//   latent_stats.json (or the same files in the folder itself);
//   tokenizer.json; <voice>.safetensors (or voices/<voice>.safetensors).
class OnDeviceSpeechSynthesisOnnxController
    : public local_ai::mojom::SpeechSynthesisWorkerHost,
      public background_web_contents::BackgroundWebContents::Delegate,
      public ProfileObserver {
 public:
  // The prefix of the voice ids of this controller: "onnx/alba".
  static constexpr char kVoiceIdPrefix[] = "onnx/";

  static OnDeviceSpeechSynthesisOnnxController* Get();

  // True with --brave-tts-onnx-dir.
  static bool IsEnabled();

  OnDeviceSpeechSynthesisOnnxController(
      const OnDeviceSpeechSynthesisOnnxController&) = delete;
  OnDeviceSpeechSynthesisOnnxController& operator=(
      const OnDeviceSpeechSynthesisOnnxController&) = delete;

  // Reads the voice list, without the model. Calls
  // content::TtsController::VoicesChanged() when the voice list is ready.
  void EnsureVoices();

  // The voices of the folder. Empty until they are read.
  const std::vector<local_ai::mojom::TtsVoicePtr>& voices() const {
    return voices_;
  }

  // Synthesizes and plays one utterance, at `volume` (0 to 1). The same
  // interface as OnDeviceSpeechSynthesisController::Synthesize(). Starts the
  // worker page if it is not running, and queues the utterance while it
  // starts. On failure the controller drops `client`.
  void Synthesize(
      const std::string& text,
      const std::string& voice_id,
      float volume,
      mojo::PendingReceiver<local_ai::mojom::TtsPlayback> playback,
      mojo::PendingRemote<local_ai::mojom::TtsPlaybackClient> client);

  // For the WebUI controller of the worker page.
  void BindWorkerHost(
      mojo::PendingReceiver<local_ai::mojom::SpeechSynthesisWorkerHost>
          receiver);

  // local_ai::mojom::SpeechSynthesisWorkerHost:
  void RegisterWorker(
      mojo::PendingRemote<local_ai::mojom::SpeechSynthesisWorker> worker)
      override;

 private:
  friend base::NoDestructor<OnDeviceSpeechSynthesisOnnxController>;
  class Utterance;

  // kIdle: no worker page. kStarting: the page loads. kLoading: the page
  // makes the ONNX Runtime sessions. kReady: the page takes utterances.
  enum class State { kIdle, kStarting, kLoading, kReady };

  OnDeviceSpeechSynthesisOnnxController();
  ~OnDeviceSpeechSynthesisOnnxController() override;

  void OnVoicesRead(std::vector<std::string> voice_ids);
  void StartWorker();
  // Closes the worker page and frees the model. The voice list stays.
  void StopWorker();
  void MaybeStartIdleTimer();
  void OnBackgroundContentsCreated(
      std::unique_ptr<background_web_contents::BackgroundWebContents> contents,
      Profile* otr_profile);
  void OnModelFilesRead(local_ai::mojom::OrtTtsModelFilesPtr files);
  void OnWorkerInit(bool success);
  // Sends the utterances that wait for the worker.
  void SendPending();
  // Fails the utterances and stops the worker.
  void Fail();
  void FailUtterances();
  // Deletes an utterance later: it calls this from its own callbacks.
  void FinishUtterance(int id);
  void KeepAudioOutputOpen();
  void MaybeScheduleSilentOutputClose();

  // background_web_contents::BackgroundWebContents::Delegate:
  void OnBackgroundContentsDestroyed(
      background_web_contents::BackgroundWebContents::DestroyReason reason)
      override;
  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

  base::FilePath dir_;
  State state_ = State::kIdle;
  // Worker starts since the last good one. The controller stops trying
  // after 3 failures.
  int start_count_ = 0;
  bool voices_requested_ = false;
  std::vector<local_ai::mojom::TtsVoicePtr> voices_;

  std::unique_ptr<background_web_contents::BackgroundWebContents>
      background_contents_;
  raw_ptr<Profile> otr_profile_ = nullptr;
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  mojo::Receiver<local_ai::mojom::SpeechSynthesisWorkerHost> host_receiver_{
      this};
  mojo::Remote<local_ai::mojom::SpeechSynthesisWorker> worker_;

  int next_utterance_id_ = 0;
  base::flat_map<int, std::unique_ptr<Utterance>> utterances_;
  // Keeps the audio device running while utterances play, as the LiteRT
  // service does. Closes 10 s after the last one.
  std::unique_ptr<speech_synthesis::SilentAudioOutput> silent_output_;
  base::OneShotTimer silent_output_timer_;
  // Stops the worker when no utterance came for the idle time.
  base::OneShotTimer idle_timer_;

  base::WeakPtrFactory<OnDeviceSpeechSynthesisOnnxController> weak_factory_{
      this};
};

}  // namespace speech

#endif  // BRAVE_BROWSER_SPEECH_ON_DEVICE_SPEECH_SYNTHESIS_ONNX_CONTROLLER_H_
