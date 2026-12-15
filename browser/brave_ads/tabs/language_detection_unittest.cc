/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_ads/tabs/language_detection.h"

#include <memory>
#include <string>

#include "chrome/browser/translate/chrome_translate_client.h"
#include "chrome/browser/translate/translate_service.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "components/language_detection/core/constants.h"
#include "components/translate/core/browser/language_state.h"
#include "components/translate/core/browser/translate_manager.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/web_contents_tester.h"
#include "net/base/network_change_notifier.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_ads {

namespace {
constexpr char kUrl[] = "https://example.test/";
}  // namespace

class BraveAdsLanguageDetectionTest : public ChromeRenderViewHostTestHarness {
 protected:
  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();
    TranslateService::InitializeForTesting(
        net::NetworkChangeNotifier::ConnectionType::CONNECTION_WIFI);
    ChromeTranslateClient::CreateForWebContents(web_contents());
    // The translate driver records the source language on the last committed
    // navigation entry, so there must be one.
    NavigateAndCommit(GURL(kUrl));
  }

  void TearDown() override {
    ChromeRenderViewHostTestHarness::TearDown();
    TranslateService::ShutdownForTesting();
  }

  void SetSourceLanguage(content::WebContents& contents,
                         const std::string& language) {
    ChromeTranslateClient::FromWebContents(&contents)
        ->GetTranslateManager()
        ->GetLanguageState()
        ->SetSourceLanguage(language);
  }
};

TEST_F(BraveAdsLanguageDetectionTest, ReturnsDetectedSourceLanguage) {
  SetSourceLanguage(*web_contents(), "fr");

  EXPECT_EQ("fr", DetectedLanguage(*web_contents()));
}

TEST_F(BraveAdsLanguageDetectionTest,
       ReturnsNulloptWhenSourceLanguageNotYetDetermined) {
  EXPECT_FALSE(DetectedLanguage(*web_contents()));
}

TEST_F(BraveAdsLanguageDetectionTest,
       ReturnsUnknownLanguageCodeWhenDetectedAsUnknown) {
  SetSourceLanguage(*web_contents(), language_detection::kUnknownLanguageCode);

  EXPECT_EQ(language_detection::kUnknownLanguageCode,
            DetectedLanguage(*web_contents()));
}

TEST_F(BraveAdsLanguageDetectionTest,
       ReturnsSourceLanguageRatherThanCurrentLanguageWhilePageIsTranslated) {
  translate::LanguageState* const language_state =
      ChromeTranslateClient::FromWebContents(web_contents())
          ->GetTranslateManager()
          ->GetLanguageState();
  language_state->SetSourceLanguage("fr");
  language_state->SetCurrentLanguage("en");

  // The page is showing its English translation, but the source language it
  // was translated from is what order extraction patterns are chosen by.
  EXPECT_EQ("fr", DetectedLanguage(*web_contents()));
}

TEST_F(BraveAdsLanguageDetectionTest,
       ReturnsNulloptWhenTranslateClientUnavailable) {
  std::unique_ptr<content::WebContents> contents_without_translate_client =
      CreateTestWebContents();

  EXPECT_FALSE(DetectedLanguage(*contents_without_translate_client));
}

}  // namespace brave_ads
