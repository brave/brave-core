/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/speech/on_device_speech_model_permission_request.h"

#include <memory>
#include <string>
#include <variant>

#include "base/functional/callback_helpers.h"
#include "base/test/test_future.h"
#include "brave/components/local_ai/core/on_device_speech_recognition.mojom-shared.h"
#include "brave/components/local_ai/core/pref_names.h"
#include "brave/components/local_ai/core/utils.h"
#include "brave/grit/brave_generated_resources.h"
#include "components/permissions/permission_request.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"

namespace speech {

using local_ai::OnDeviceSpeechModel;

class OnDeviceSpeechModelPermissionRequestUnitTest : public testing::Test {
 public:
  void SetUp() override {
    local_ai::prefs::RegisterLocalStatePrefs(local_state_.registry());
    local_ai::prefs::RegisterProfilePrefs(profile_prefs_.registry());
  }

 protected:
  std::unique_ptr<OnDeviceSpeechModelPermissionRequest> CreateRequest(
      OnDeviceSpeechModel model = OnDeviceSpeechModel::kEnglish) {
    return std::make_unique<OnDeviceSpeechModelPermissionRequest>(
        model, local_state_, profile_prefs_, GURL("https://example.com"),
        allowed_.GetCallback());
  }

  // The text that the prompt shows for `request`.
  std::u16string GetPromptText(
      const OnDeviceSpeechModelPermissionRequest& request) {
    return static_cast<const permissions::PermissionRequest&>(request)
        .GetMessageTextFragment();
  }

  bool IsAskEnabled() {
    return profile_prefs_.GetBoolean(
        local_ai::prefs::kAskEnableOnDeviceSpeechModel);
  }

  TestingPrefServiceSimple local_state_;
  TestingPrefServiceSimple profile_prefs_;
  base::test::TestFuture<bool> allowed_;
};

// The prompt for the multilingual model says that it replaces the English model
// only while the English model is enabled. The prompt reads the enabled model
// when it shows.
TEST_F(OnDeviceSpeechModelPermissionRequestUnitTest,
       MultilingualPromptSaysItReplacesTheEnglishModel) {
  const std::u16string download_text =
      l10n_util::GetStringUTF16(IDS_ON_DEVICE_SPEECH_MODEL_PERMISSION_FRAGMENT);
  const std::u16string replace_text = l10n_util::GetStringUTF16(
      IDS_ON_DEVICE_SPEECH_MULTILINGUAL_MODEL_REPLACES_ENGLISH_PERMISSION_FRAGMENT);
  auto english = CreateRequest(OnDeviceSpeechModel::kEnglish);
  auto multilingual = CreateRequest(OnDeviceSpeechModel::kMultilingual);

  // No model is enabled.
  EXPECT_EQ(download_text, GetPromptText(*english));
  EXPECT_EQ(download_text, GetPromptText(*multilingual));

  local_ai::EnableOnDeviceSpeechModel(local_state_,
                                      OnDeviceSpeechModel::kEnglish);
  EXPECT_EQ(download_text, GetPromptText(*english));
  EXPECT_EQ(replace_text, GetPromptText(*multilingual));
}

// "Don't ask again" is kept only on a block.
TEST_F(OnDeviceSpeechModelPermissionRequestUnitTest, DenyWithDontAskAgain) {
  auto request = CreateRequest();
  request->set_dont_ask_again(true);
  request->PermissionDenied();

  ASSERT_TRUE(allowed_.IsReady());
  EXPECT_FALSE(allowed_.Get());
  EXPECT_FALSE(IsAskEnabled());
}

// A request that joined the prompt gets the block of the user without the
// checkbox, which only the shown request has. It keeps "Don't ask again".
TEST_F(OnDeviceSpeechModelPermissionRequestUnitTest,
       DenyOfAJoinedRequestKeepsDontAskAgain) {
  auto shown = CreateRequest();
  OnDeviceSpeechModelPermissionRequest joined(
      OnDeviceSpeechModel::kEnglish, local_state_, profile_prefs_,
      GURL("https://example.com"), base::DoNothing());
  shown->set_dont_ask_again(true);
  shown->PermissionDenied();
  joined.PermissionDenied();

  EXPECT_FALSE(IsAskEnabled());
}

// A plain block must not stop the prompt for good.
TEST_F(OnDeviceSpeechModelPermissionRequestUnitTest,
       DenyWithoutDontAskAgainKeepsAsking) {
  auto request = CreateRequest();
  request->PermissionDenied();

  ASSERT_TRUE(allowed_.IsReady());
  EXPECT_FALSE(allowed_.Get());
  EXPECT_TRUE(IsAskEnabled());
}

// Dismissing saves nothing, even with the checkbox checked.
TEST_F(OnDeviceSpeechModelPermissionRequestUnitTest, DismissSavesNothing) {
  auto request = CreateRequest();
  request->set_dont_ask_again(true);
  request->Cancelled(/*is_final_decision=*/true);

  ASSERT_TRUE(allowed_.IsReady());
  EXPECT_FALSE(allowed_.Get());
  EXPECT_TRUE(IsAskEnabled());
}

// A non-final cancel is not a decision. A final decision can follow.
TEST_F(OnDeviceSpeechModelPermissionRequestUnitTest, NonFinalCancelWaits) {
  auto request = CreateRequest();
  request->Cancelled(/*is_final_decision=*/false);
  EXPECT_FALSE(allowed_.IsReady());

  request->PermissionGranted(std::monostate(), /*is_one_time=*/false);
  ASSERT_TRUE(allowed_.IsReady());
  EXPECT_TRUE(allowed_.Get());
}

}  // namespace speech
