/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_SPEECH_BRAVE_TTS_ENGINE_DELEGATE_H_
#define BRAVE_BROWSER_SPEECH_BRAVE_TTS_ENGINE_DELEGATE_H_

#include <memory>
#include <string>
#include <vector>

#include "content/public/browser/tts_controller.h"

namespace base {
template <typename T>
class NoDestructor;
}  // namespace base

namespace speech {

// The engine ID of the on-device voices. It is not an extension ID, so it
// cannot match a chrome.ttsEngine extension.
inline constexpr char kBraveTtsEngineId[] = "brave-on-device-tts";

// Prototype. The engine delegate of content::TtsController in Brave. It
// replaces TtsExtensionEngine, which Chrome installs, and always sends the
// calls for the voices of chrome.ttsEngine extensions to TtsExtensionEngine.
// It also adds the on-device voices of OnDeviceSpeechSynthesisController and
// speaks them. With the feature off, that controller has no voices, so the
// delegate only forwards. All methods run on the UI thread.
class BraveTtsEngineDelegate : public content::TtsEngineDelegate {
 public:
  static BraveTtsEngineDelegate* GetInstance();

  // Puts the delegate in content::TtsController, in place of
  // TtsExtensionEngine. Call it after Chrome installs TtsExtensionEngine.
  static void Install();

  BraveTtsEngineDelegate(const BraveTtsEngineDelegate&) = delete;
  BraveTtsEngineDelegate& operator=(const BraveTtsEngineDelegate&) = delete;

  // content::TtsEngineDelegate:
  void GetVoices(content::BrowserContext* browser_context,
                 const GURL& source_url,
                 std::vector<content::VoiceData>* out_voices) override;
  void Speak(content::TtsUtterance* utterance,
             const content::VoiceData& voice) override;
  void Stop(content::TtsUtterance* utterance) override;
  void Pause(content::TtsUtterance* utterance) override;
  void Resume(content::TtsUtterance* utterance) override;
  void UninstallLanguageRequest(content::BrowserContext* browser_context,
                                const std::string& lang,
                                const std::string& client_id,
                                int source,
                                bool uninstall_immediately) override;
  void InstallLanguageRequest(content::BrowserContext* browser_context,
                              const std::string& lang,
                              const std::string& client_id,
                              int source) override;
  void LanguageStatusRequest(content::BrowserContext* browser_context,
                             const std::string& lang,
                             const std::string& client_id,
                             int source) override;
  void LoadBuiltInTtsEngine(content::BrowserContext* browser_context) override;
  bool IsBuiltInTtsEngineInitialized(
      content::BrowserContext* browser_context) override;

 private:
  friend base::NoDestructor<BraveTtsEngineDelegate>;
  class Utterance;

  BraveTtsEngineDelegate();
  ~BraveTtsEngineDelegate() override;

  bool IsBraveUtterance(content::TtsUtterance* utterance) const;
  // Sends `event_type` for `utterance_id` to the TtsController. After END or
  // ERROR, the current utterance goes away.
  void SendEvent(int utterance_id,
                 content::TtsEventType event_type,
                 int char_index,
                 int length,
                 const std::string& error_message);
  // Deletes the current utterance later, because the call can come from
  // inside one of its own callbacks.
  void ReleaseCurrentUtterance();
  void SetLiteRtUtteranceActive(bool active);

  std::unique_ptr<Utterance> current_;
  // True when `current_` has a LiteRT voice, false for an ONNX voice.
  bool current_is_litert_ = false;
};

}  // namespace speech

#endif  // BRAVE_BROWSER_SPEECH_BRAVE_TTS_ENGINE_DELEGATE_H_
