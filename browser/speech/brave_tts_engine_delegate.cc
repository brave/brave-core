/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/speech/brave_tts_engine_delegate.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "brave/browser/speech/on_device_speech_synthesis_controller.h"
#include "brave/browser/speech/on_device_speech_synthesis_onnx_controller.h"
#include "brave/components/local_ai/core/on_device_speech_synthesis.mojom.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/speech/extension_api/tts_engine_extension_api.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/tts_utterance.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace speech {

namespace {

std::string GetVoiceName(const local_ai::mojom::TtsVoice& voice) {
  return "Brave " + voice.display_name;
}

}  // namespace

// One utterance. The service synthesizes and plays it, and sends its events
// when they are audible.
class BraveTtsEngineDelegate::Utterance
    : public local_ai::mojom::TtsPlaybackClient {
 public:
  Utterance(BraveTtsEngineDelegate* owner, int id) : owner_(owner), id_(id) {}
  ~Utterance() override = default;

  int id() const { return id_; }

  // The pipes for OnDeviceSpeechSynthesisController::Synthesize().
  mojo::PendingReceiver<local_ai::mojom::TtsPlayback> BindPlayback() {
    return playback_.BindNewPipeAndPassReceiver();
  }
  mojo::PendingRemote<local_ai::mojom::TtsPlaybackClient> BindClient() {
    auto remote = client_receiver_.BindNewPipeAndPassRemote();
    client_receiver_.set_disconnect_handler(base::BindOnce(
        &Utterance::OnClientDisconnected, base::Unretained(this)));
    return remote;
  }

  // Closes the pipes: the service stops the audio and the synthesis.
  void Cancel() {
    cancelled_ = true;
    playback_.reset();
    client_receiver_.reset();
  }

  void Pause() {
    if (playback_.is_bound()) {
      playback_->Pause();
    }
    owner_->SendEvent(id_, content::TTS_EVENT_PAUSE, last_char_index_, -1,
                      std::string());
  }

  void Resume() {
    if (playback_.is_bound()) {
      playback_->Resume();
    }
    owner_->SendEvent(id_, content::TTS_EVENT_RESUME, last_char_index_, -1,
                      std::string());
  }

  // local_ai::mojom::TtsPlaybackClient:
  void OnStart() override {
    VLOG(1) << "BraveTtsEngineDelegate: playback started "
            << (base::TimeTicks::Now() - created_).InMilliseconds()
            << " ms after Speak()";
    owner_->SendEvent(id_, content::TTS_EVENT_START, 0, -1, std::string());
  }
  void OnWord(uint32_t start_char, uint32_t end_char) override {
    if (end_char < start_char) {
      client_receiver_.ReportBadMessage("A word ends before it starts.");
      return;
    }
    last_char_index_ = static_cast<int>(start_char);
    owner_->SendEvent(id_, content::TTS_EVENT_WORD, last_char_index_,
                      static_cast<int>(end_char - start_char), std::string());
  }
  void OnEnd() override {
    done_ = true;
    owner_->SendEvent(id_, content::TTS_EVENT_END, -1, -1, std::string());
  }
  void OnError() override {
    done_ = true;
    owner_->SendEvent(id_, content::TTS_EVENT_ERROR, -1, -1,
                      "On-device speech synthesis failed.");
  }

 private:
  void OnClientDisconnected() {
    if (!done_ && !cancelled_) {
      done_ = true;
      owner_->SendEvent(id_, content::TTS_EVENT_ERROR, -1, -1,
                        "On-device speech synthesis is not available.");
    }
  }

  const raw_ptr<BraveTtsEngineDelegate> owner_;
  const int id_;
  const base::TimeTicks created_ = base::TimeTicks::Now();
  int last_char_index_ = 0;
  bool cancelled_ = false;
  bool done_ = false;
  mojo::Remote<local_ai::mojom::TtsPlayback> playback_;
  mojo::Receiver<local_ai::mojom::TtsPlaybackClient> client_receiver_{this};
};

// static
BraveTtsEngineDelegate* BraveTtsEngineDelegate::GetInstance() {
  static base::NoDestructor<BraveTtsEngineDelegate> instance;
  return instance.get();
}

// static
void BraveTtsEngineDelegate::Install() {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  content::TtsController::GetInstance()->SetTtsEngineDelegate(GetInstance());
}

BraveTtsEngineDelegate::BraveTtsEngineDelegate() = default;
BraveTtsEngineDelegate::~BraveTtsEngineDelegate() = default;

void BraveTtsEngineDelegate::GetVoices(
    content::BrowserContext* browser_context,
    const GURL& source_url,
    std::vector<content::VoiceData>* out_voices) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  TtsExtensionEngine::GetInstance()->GetVoices(browser_context, source_url,
                                               out_voices);
  if (!browser_context ||
      Profile::FromBrowserContext(browser_context)->IsTor()) {
    return;
  }
  auto* controller = OnDeviceSpeechSynthesisController::Get();
  controller->EnsureStarted();
  // The LiteRT voices, then the ONNX voices (prototype, --brave-tts-onnx-dir).
  auto* onnx_controller = OnDeviceSpeechSynthesisOnnxController::Get();
  onnx_controller->EnsureVoices();
  std::vector<const local_ai::mojom::TtsVoice*> voices;
  for (const auto& voice : controller->voices()) {
    voices.push_back(voice.get());
  }
  for (const auto& voice : onnx_controller->voices()) {
    voices.push_back(voice.get());
  }
  for (const local_ai::mojom::TtsVoice* voice : voices) {
    content::VoiceData& data = out_voices->emplace_back();
    data.name = GetVoiceName(*voice);
    data.lang = voice->locale;
    data.engine_id = kBraveTtsEngineId;
    data.native = false;
    data.remote = false;
    data.events = {
        content::TTS_EVENT_START,     content::TTS_EVENT_END,
        content::TTS_EVENT_WORD,      content::TTS_EVENT_PAUSE,
        content::TTS_EVENT_RESUME,    content::TTS_EVENT_ERROR,
        content::TTS_EVENT_CANCELLED, content::TTS_EVENT_INTERRUPTED};
  }
}

void BraveTtsEngineDelegate::Speak(content::TtsUtterance* utterance,
                                   const content::VoiceData& voice) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (voice.engine_id != kBraveTtsEngineId) {
    TtsExtensionEngine::GetInstance()->Speak(utterance, voice);
    return;
  }
  ReleaseCurrentUtterance();

  auto* controller = OnDeviceSpeechSynthesisController::Get();
  auto* onnx_controller = OnDeviceSpeechSynthesisOnnxController::Get();
  const local_ai::mojom::TtsVoice* brave_voice = nullptr;
  current_is_litert_ = false;
  for (const auto& candidate : controller->voices()) {
    if (GetVoiceName(*candidate) == voice.name) {
      brave_voice = candidate.get();
      current_is_litert_ = true;
      break;
    }
  }
  for (const auto& candidate : onnx_controller->voices()) {
    if (!brave_voice && GetVoiceName(*candidate) == voice.name) {
      brave_voice = candidate.get();
    }
  }

  const int id = utterance->GetId();
  current_ = std::make_unique<Utterance>(this, id);
  if (!brave_voice) {
    // The TtsController is still in SpeakNow(), so send the error later.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&BraveTtsEngineDelegate::SendEvent,
                       base::Unretained(this), id, content::TTS_EVENT_ERROR, -1,
                       -1, "The on-device voice is not available."));
    return;
  }
  const float volume =
      static_cast<float>(utterance->GetContinuousParameters().volume);
  if (!current_is_litert_) {
    onnx_controller->Synthesize(utterance->GetText(), brave_voice->voice_id,
                                volume, current_->BindPlayback(),
                                current_->BindClient());
    return;
  }
  controller->SetUtteranceActive(true);
  controller->Synthesize(utterance->GetText(), brave_voice->voice_id, volume,
                         current_->BindPlayback(), current_->BindClient());
}

void BraveTtsEngineDelegate::Stop(content::TtsUtterance* utterance) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (!IsBraveUtterance(utterance)) {
    TtsExtensionEngine::GetInstance()->Stop(utterance);
    return;
  }
  if (current_ && current_->id() == utterance->GetId()) {
    ReleaseCurrentUtterance();
  }
}

void BraveTtsEngineDelegate::Pause(content::TtsUtterance* utterance) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (!IsBraveUtterance(utterance)) {
    TtsExtensionEngine::GetInstance()->Pause(utterance);
    return;
  }
  if (current_ && current_->id() == utterance->GetId()) {
    current_->Pause();
    SetLiteRtUtteranceActive(false);
  }
}

void BraveTtsEngineDelegate::Resume(content::TtsUtterance* utterance) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (!IsBraveUtterance(utterance)) {
    TtsExtensionEngine::GetInstance()->Resume(utterance);
    return;
  }
  if (current_ && current_->id() == utterance->GetId()) {
    SetLiteRtUtteranceActive(true);
    current_->Resume();
  }
}

void BraveTtsEngineDelegate::UninstallLanguageRequest(
    content::BrowserContext* browser_context,
    const std::string& lang,
    const std::string& client_id,
    int source,
    bool uninstall_immediately) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  TtsExtensionEngine::GetInstance()->UninstallLanguageRequest(
      browser_context, lang, client_id, source, uninstall_immediately);
}

void BraveTtsEngineDelegate::InstallLanguageRequest(
    content::BrowserContext* browser_context,
    const std::string& lang,
    const std::string& client_id,
    int source) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  TtsExtensionEngine::GetInstance()->InstallLanguageRequest(
      browser_context, lang, client_id, source);
}

void BraveTtsEngineDelegate::LanguageStatusRequest(
    content::BrowserContext* browser_context,
    const std::string& lang,
    const std::string& client_id,
    int source) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  TtsExtensionEngine::GetInstance()->LanguageStatusRequest(
      browser_context, lang, client_id, source);
}

void BraveTtsEngineDelegate::LoadBuiltInTtsEngine(
    content::BrowserContext* browser_context) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  TtsExtensionEngine::GetInstance()->LoadBuiltInTtsEngine(browser_context);
}

bool BraveTtsEngineDelegate::IsBuiltInTtsEngineInitialized(
    content::BrowserContext* browser_context) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  // A false value holds every utterance in the queue, also for OS voices.
  return TtsExtensionEngine::GetInstance()->IsBuiltInTtsEngineInitialized(
      browser_context);
}

bool BraveTtsEngineDelegate::IsBraveUtterance(
    content::TtsUtterance* utterance) const {
  return utterance && utterance->GetEngineId() == kBraveTtsEngineId;
}

void BraveTtsEngineDelegate::SendEvent(int utterance_id,
                                       content::TtsEventType event_type,
                                       int char_index,
                                       int length,
                                       const std::string& error_message) {
  if (!current_ || current_->id() != utterance_id) {
    return;
  }
  if (event_type == content::TTS_EVENT_END ||
      event_type == content::TTS_EVENT_ERROR) {
    // Release first: the TtsController can call Speak() for the next
    // utterance from inside OnTtsEvent().
    ReleaseCurrentUtterance();
  }
  content::TtsController::GetInstance()->OnTtsEvent(
      utterance_id, event_type, char_index, length, error_message);
}

void BraveTtsEngineDelegate::SetLiteRtUtteranceActive(bool active) {
  // The LiteRT service stops after an idle time, but not while an utterance
  // plays.
  if (current_is_litert_) {
    OnDeviceSpeechSynthesisController::Get()->SetUtteranceActive(active);
  }
}

void BraveTtsEngineDelegate::ReleaseCurrentUtterance() {
  if (!current_) {
    return;
  }
  current_->Cancel();
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(current_));
  SetLiteRtUtteranceActive(false);
}

}  // namespace speech
