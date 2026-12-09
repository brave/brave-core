/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/ai_chat/dictation_handler.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "brave/components/ai_chat/core/common/pref_names.h"
#include "brave/components/local_ai/buildflags/buildflags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/common/webui_url_constants.h"
#include "components/prefs/pref_service.h"

#if BUILDFLAG(ENABLE_LOCAL_AI)
#include "brave/components/local_ai/core/on_device_speech_locales.h"
#include "brave/components/local_ai/core/utils.h"
#endif

namespace ai_chat {

DictationHandler::DictationHandler(
    Profile& profile,
    const PrefService& local_state,
    mojo::PendingReceiver<mojom::DictationHandler> receiver)
    : profile_(profile),
      local_state_(local_state),
      receiver_(this, std::move(receiver)) {}

DictationHandler::~DictationHandler() = default;

void DictationHandler::GetDictationLocales(
    GetDictationLocalesCallback callback) {
#if !BUILDFLAG(ENABLE_LOCAL_AI)
  // This build has no on-device speech recognition.
  std::move(callback).Run({}, std::string(), false);
#else   // !BUILDFLAG(ENABLE_LOCAL_AI)
  std::vector<std::string> locales =
      local_ai::GetInstalledOnDeviceSpeechLocales();
  // The locale that the user chose, else the first.
  std::string selected_locale =
      profile_->GetPrefs()->GetString(prefs::kBraveAIChatDictationLocale);
  if (!std::ranges::contains(locales, selected_locale)) {
    selected_locale = locales.empty() ? std::string() : locales.front();
  }
  std::move(callback).Run(
      std::move(locales), std::move(selected_locale),
      local_ai::CanDownloadMoreOnDeviceSpeechLocales(&*local_state_));
#endif  // !BUILDFLAG(ENABLE_LOCAL_AI)
}

void DictationHandler::SetDictationLocale(const std::string& locale) {
#if BUILDFLAG(ENABLE_LOCAL_AI)
  if (!std::ranges::contains(local_ai::GetOnDeviceSpeechLocales(), locale,
                             &local_ai::OnDeviceSpeechLocale::tag)) {
    return;
  }
  profile_->GetPrefs()->SetString(prefs::kBraveAIChatDictationLocale, locale);
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)
}

void DictationHandler::OpenDictationSettings() {
  // The setting of the on-device speech model is on the privacy page.
  chrome::ShowSettingsSubPageForProfile(&*profile_, chrome::kPrivacySubPage);
}

}  // namespace ai_chat
