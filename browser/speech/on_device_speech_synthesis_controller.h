/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_SPEECH_ON_DEVICE_SPEECH_SYNTHESIS_CONTROLLER_H_
#define BRAVE_BROWSER_SPEECH_ON_DEVICE_SPEECH_SYNTHESIS_CONTROLLER_H_

#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "brave/components/local_ai/core/on_device_speech_synthesis.mojom.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace base {
template <typename T>
class NoDestructor;
}  // namespace base

namespace speech {

// Prototype. Owns the text-to-speech utility process, which runs PocketTTS
// on TFLite. The model folder comes from --brave-tts-model-dir. There is no
// model component and no state yet.
//
// The model folder has one folder for each language, with a manifest.json
// (for example en-US/ and fr-FR/), and core/ with the shared decoder. A
// folder with only one language, with or without a manifest, also works.
//
// The controller reads the manifests when it starts, so the voice list of all
// languages is ready before a model loads. The service has one language
// loaded at a time. A voice of another language loads that language first.
//
// After an idle time with no utterance (--brave-tts-idle-seconds, default
// 60), the controller stops the service, which frees its memory. The voice
// list stays. The next utterance starts the service again.
class OnDeviceSpeechSynthesisController {
 public:
  static OnDeviceSpeechSynthesisController* Get();

  // True when the feature is on and --brave-tts-model-dir is set.
  static bool IsEnabled();

  OnDeviceSpeechSynthesisController(const OnDeviceSpeechSynthesisController&) =
      delete;
  OnDeviceSpeechSynthesisController& operator=(
      const OnDeviceSpeechSynthesisController&) = delete;

  // Reads the manifests and starts the service, if they are not started.
  // When the voice list is ready, the controller calls
  // content::TtsController::VoicesChanged().
  void EnsureStarted();

  // The voices of all languages. Empty until the manifests are read. A
  // `voice_id` is "<language>/<voice>", for example "fr-FR/estelle".
  const std::vector<local_ai::mojom::TtsVoicePtr>& voices() const {
    return voices_;
  }

  // Synthesizes and plays one utterance in the service, at `volume` (0 to 1).
  // Queues it while the manifests or its language load. On failure the
  // controller drops `client`.
  void Synthesize(
      const std::string& text,
      const std::string& voice_id,
      float volume,
      mojo::PendingReceiver<local_ai::mojom::TtsPlayback> playback,
      mojo::PendingRemote<local_ai::mojom::TtsPlaybackClient> client);

  // True while an utterance of a Brave voice plays (not paused). The service
  // does not stop for idle time then, so that the next utterance (for
  // example the next Speedreader paragraph) does not wait for a restart.
  void SetUtteranceActive(bool active);

  // One language folder.
  struct Language {
    Language();
    Language(Language&&);
    Language& operator=(Language&&);
    ~Language();

    // The locale, for example "fr-FR". Empty for a folder without a
    // manifest.
    std::string id;
    base::FilePath dir;
    // The shared streaming decoder. Empty: mimi_stream.tflite in `dir`.
    base::FilePath streaming_decoder;
    local_ai::mojom::PocketTtsTextRulesPtr text_rules;
    // Voice id and file.
    std::vector<std::pair<std::string, base::FilePath>> voice_files;
  };

  struct Catalog {
    Catalog();
    Catalog(Catalog&&);
    Catalog& operator=(Catalog&&);
    ~Catalog();

    std::vector<Language> languages;
    std::vector<local_ai::mojom::TtsVoicePtr> voices;
  };

 private:
  friend base::NoDestructor<OnDeviceSpeechSynthesisController>;

  enum class State {
    kIdle,
    // The manifests are read and the service starts.
    kStarting,
    kReady,
    // There is no usable model folder. The controller does not try again.
    kFailed,
  };

  struct PendingRequest {
    PendingRequest();
    PendingRequest(PendingRequest&&);
    PendingRequest& operator=(PendingRequest&&);
    ~PendingRequest();

    std::string text;
    std::string language;
    std::string voice;
    float volume = 1.0f;
    mojo::PendingReceiver<local_ai::mojom::TtsPlayback> playback;
    mojo::PendingRemote<local_ai::mojom::TtsPlaybackClient> client;
  };

  OnDeviceSpeechSynthesisController();
  ~OnDeviceSpeechSynthesisController();

  const Language* FindLanguage(const std::string& id) const;
  // Starts the utility process and warms up its audio output. LoadLanguage()
  // calls it again after an idle stop.
  void LaunchService();
  // Sends a request for the loaded language to the service.
  void SendToService(PendingRequest request);
  void OnUtteranceDone();
  // Starts the idle timer when the service has no work.
  void MaybeStartIdleTimer();
  // Stops the service after the idle time. Keeps the voice list.
  void StopIdleService();
  void OnCatalogRead(Catalog catalog);
  // Opens the files of `language` and loads them in the service, unless a
  // load runs. Then sends the queued requests of the loaded language.
  void LoadLanguage(const std::string& language);
  void OnFilesOpened(const std::string& language,
                     local_ai::mojom::PocketTtsModelFilesPtr files);
  void OnLanguageLoaded(const std::string& language,
                        bool success,
                        std::vector<local_ai::mojom::TtsVoicePtr> voices);
  // Sends the queued requests of the loaded language, and loads the language
  // of the next queued request.
  void DrainPending();
  void OnServiceDisconnected();
  // Stops the service, drops the queued requests and goes to `new_state`.
  void TearDown(State new_state);

  State state_ = State::kIdle;
  // Service restarts after a crash. Limited, so that a model that crashes
  // the service does not make a loop.
  int start_count_ = 0;

  std::vector<Language> languages_;
  std::vector<local_ai::mojom::TtsVoicePtr> voices_;
  // The language in the service, and the language that loads.
  std::string loaded_language_;
  std::string loading_language_;
  bool language_loaded_ = false;
  bool language_loading_ = false;
  std::vector<PendingRequest> pending_requests_;
  // Utterances in the service that did not reply yet.
  int in_flight_ = 0;
  bool utterance_active_ = false;
  base::OneShotTimer idle_timer_;
  mojo::Remote<local_ai::mojom::SpeechSynthesisService> service_;

  base::WeakPtrFactory<OnDeviceSpeechSynthesisController> weak_factory_{this};
};

}  // namespace speech

#endif  // BRAVE_BROWSER_SPEECH_ON_DEVICE_SPEECH_SYNTHESIS_CONTROLLER_H_
