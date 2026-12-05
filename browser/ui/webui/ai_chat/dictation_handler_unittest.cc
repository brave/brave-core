/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/ai_chat/dictation_handler.h"

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "brave/components/local_ai/core/features.h"
#include "brave/components/local_ai/core/on_device_speech_models_state.h"
#include "brave/components/local_ai/core/on_device_speech_recognition.mojom-shared.h"
#include "brave/components/local_ai/core/pref_names.h"
#include "chrome/test/base/testing_profile.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/testing_pref_service.h"
#include "content/public/test/browser_task_environment.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ai_chat {

// Brave can offer both speech models. No model is on disk until a test installs
// one.
class DictationHandlerTest : public testing::Test {
 public:
  DictationHandlerTest() {
    local_ai::prefs::RegisterLocalStatePrefs(local_state_.registry());
  }

  void TearDown() override {
    auto* state = local_ai::OnDeviceSpeechModelsState::GetInstance();
    state->SetInstallDir(local_ai::OnDeviceSpeechModel::kEnglish,
                         base::FilePath());
    state->SetInstallDir(local_ai::OnDeviceSpeechModel::kMultilingual,
                         base::FilePath());
  }

 protected:
  struct DictationLocales {
    std::vector<std::string> locales;
    std::string selected_locale;
    bool can_download_more_locales = false;
  };

  void InstallModel(local_ai::OnDeviceSpeechModel model) {
    local_ai::OnDeviceSpeechModelsState::GetInstance()->SetInstallDir(
        model, base::FilePath(FILE_PATH_LITERAL("/brave/speech/models")));
  }

  DictationLocales GetDictationLocales() {
    base::test::TestFuture<const std::vector<std::string>&, const std::string&,
                           bool>
        future;
    handler_.GetDictationLocales(future.GetCallback());
    auto [locales, selected_locale, can_download_more_locales] = future.Take();
    return {locales, selected_locale, can_download_more_locales};
  }

  // Initialized before the task environment starts its threads.
  base::test::ScopedFeatureList feature_list_{
      local_ai::kBraveOnDeviceSpeechRecognition};
  base::test::ScopedFeatureList multilingual_feature_list_{
      local_ai::kBraveOnDeviceSpeechMultilingual};
  content::BrowserTaskEnvironment task_environment_;
  TestingProfile profile_;
  TestingPrefServiceSimple local_state_;
  DictationHandler handler_{profile_, local_state_,
                            mojo::PendingReceiver<mojom::DictationHandler>()};
};

TEST_F(DictationHandlerTest, GetDictationLocales_NoModel) {
  const DictationLocales result = GetDictationLocales();

  // No locale works yet, but Brave can download a model.
  EXPECT_THAT(result.locales, testing::IsEmpty());
  EXPECT_EQ(result.selected_locale, "");
  EXPECT_TRUE(result.can_download_more_locales);
}

TEST_F(DictationHandlerTest, GetDictationLocales_LocalAIOff) {
  local_state_.SetBoolean(local_ai::prefs::kBraveLocalAIEnabled, false);

  // With the Local AI switch off, Brave offers no model to download.
  EXPECT_FALSE(GetDictationLocales().can_download_more_locales);
}

TEST_F(DictationHandlerTest, GetDictationLocales_EnglishModel) {
  InstallModel(local_ai::OnDeviceSpeechModel::kEnglish);
  handler_.SetDictationLocale("de-DE");

  const DictationLocales result = GetDictationLocales();

  // The English model serves only en-US, so dictation uses en-US, not the
  // chosen de-DE. The multilingual model serves more locales.
  EXPECT_THAT(result.locales, testing::ElementsAre("en-US"));
  EXPECT_EQ(result.selected_locale, "en-US");
  EXPECT_TRUE(result.can_download_more_locales);
}

TEST_F(DictationHandlerTest, GetDictationLocales_MultilingualModel) {
  InstallModel(local_ai::OnDeviceSpeechModel::kMultilingual);

  const DictationLocales result = GetDictationLocales();

  EXPECT_THAT(result.locales, testing::Contains("de-DE"));
  // The user chose no locale, so dictation uses the first.
  EXPECT_EQ(result.selected_locale, "en-US");
  EXPECT_FALSE(result.can_download_more_locales);
}

TEST_F(DictationHandlerTest, GetDictationLocales_SavedLocale) {
  InstallModel(local_ai::OnDeviceSpeechModel::kMultilingual);
  handler_.SetDictationLocale("de-DE");

  // The locale that the user chose, not the first.
  EXPECT_EQ(GetDictationLocales().selected_locale, "de-DE");
}

TEST_F(DictationHandlerTest, SetDictationLocale_IgnoresOtherTags) {
  handler_.SetDictationLocale("de-DE");

  // No locale serves "zh-CN". "de-AT" resolves to "de-DE", but it is not a tag
  // of the locale table.
  handler_.SetDictationLocale("zh-CN");
  handler_.SetDictationLocale("de-AT");

  EXPECT_EQ(profile_.GetPrefs()->GetString(prefs::kBraveAIChatDictationLocale),
            "de-DE");
}

}  // namespace ai_chat
