/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/speech/brave_tts_engine_delegate.h"

#include <memory>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/path_service.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "brave/browser/speech/on_device_speech_synthesis_controller.h"
#include "brave/components/constants/brave_paths.h"
#include "chrome/browser/extensions/extension_apitest.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/speech/extension_api/tts_engine_extension_api.h"
#include "content/public/browser/tts_controller.h"
#include "content/public/browser/tts_utterance.h"
#include "content/public/test/browser_test.h"
#include "extensions/common/extension.h"
#include "extensions/test/extension_test_message_listener.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "url/gurl.h"

namespace speech {

namespace {

using ::testing::AllOf;
using ::testing::Contains;
using ::testing::ElementsAre;
using ::testing::Field;

// The voice in the manifest of the test extension.
constexpr char kExtensionVoice[] = "Test Extension Voice";

}  // namespace

class BraveTtsEngineDelegateBrowserTest : public extensions::ExtensionApiTest {
 protected:
  void SetUpOnMainThread() override {
    extensions::ExtensionApiTest::SetUpOnMainThread();
    ASSERT_TRUE(
        base::PathService::Get(brave::DIR_TEST_DATA, &brave_test_data_dir_));
  }

  base::FilePath brave_test_data_dir_;
};

// Brave installs its engine delegate also when the on-device voices are off.
// The delegate lists the voice of a chrome.ttsEngine extension, and sends
// each call for it to the extension, in the order of the calls.
IN_PROC_BROWSER_TEST_F(BraveTtsEngineDelegateBrowserTest,
                       SendsExtensionVoiceCallsToExtension) {
  ASSERT_FALSE(OnDeviceSpeechSynthesisController::IsEnabled());

  ExtensionTestMessageListener ready_listener("ready");
  const extensions::Extension* extension = LoadExtension(
      brave_test_data_dir_.AppendASCII("extensions/api_test/tts_engine_calls"));
  ASSERT_TRUE(extension);
  ASSERT_TRUE(ready_listener.WaitUntilSatisfied());

  content::TtsController* tts_controller =
      content::TtsController::GetInstance();
  std::vector<content::VoiceData> voices;
  tts_controller->GetVoices(profile(), GURL(), &voices);
  // GetVoices() gets the TtsPlatform, which installs the engine delegate.
  EXPECT_EQ(BraveTtsEngineDelegate::GetInstance(),
            tts_controller->GetTtsEngineDelegate());
  EXPECT_THAT(
      voices,
      Contains(AllOf(Field(&content::VoiceData::name, kExtensionVoice),
                     Field(&content::VoiceData::engine_id, extension->id()))));

  // The extension sends one message for each call that it gets.
  std::vector<std::string> calls;
  ExtensionTestMessageListener calls_listener;
  calls_listener.set_extension_id(extension->id());
  calls_listener.SetOnRepeatedlySatisfied(
      base::BindLambdaForTesting([&](const std::string& message) {
        calls.push_back(message);
        calls_listener.Reset();
      }));
  ExtensionTestMessageListener last_call_listener("status:it");

  std::unique_ptr<content::TtsUtterance> utterance =
      content::TtsUtterance::Create(profile());
  utterance->SetText("Hello");
  utterance->SetVoiceName(kExtensionVoice);
  tts_controller->SpeakOrEnqueue(std::move(utterance));
  // The controller holds the utterance in its queue until the OS voices are
  // loaded. Pause() and Resume() reach the engine only for the current
  // utterance.
  ASSERT_TRUE(
      base::test::RunUntil([&] { return tts_controller->IsSpeaking(); }));
  tts_controller->Pause();
  tts_controller->Resume();
  tts_controller->Stop();
  const int source =
      static_cast<int>(tts_engine_events::TtsClientSource::CHROMEFEATURE);
  tts_controller->InstallLanguageRequest(profile(), "fr", "client", source);
  tts_controller->UninstallLanguageRequest(profile(), "de", "client", source,
                                           /*uninstall_immediately=*/true);
  tts_controller->LanguageStatusRequest(profile(), "it", "client", source);

  ASSERT_TRUE(last_call_listener.WaitUntilSatisfied());
  EXPECT_THAT(calls, ElementsAre("speak:Hello", "pause", "resume", "stop",
                                 "install:fr", "uninstall:de", "status:it"));
}

}  // namespace speech
