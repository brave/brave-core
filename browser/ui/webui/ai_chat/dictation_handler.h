/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_WEBUI_AI_CHAT_DICTATION_HANDLER_H_
#define BRAVE_BROWSER_UI_WEBUI_AI_CHAT_DICTATION_HANDLER_H_

#include <string>

#include "base/memory/raw_ref.h"
#include "brave/components/ai_chat/core/common/mojom/dictation.mojom.h"
#include "build/build_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"

static_assert(!BUILDFLAG(IS_ANDROID));

class PrefService;
class Profile;

namespace ai_chat {

// Serves dictation in the Leo composer for one WebUI.
class DictationHandler : public mojom::DictationHandler {
 public:
  // `local_state` holds the Local AI switch.
  DictationHandler(Profile& profile,
                   const PrefService& local_state,
                   mojo::PendingReceiver<mojom::DictationHandler> receiver);
  DictationHandler(const DictationHandler&) = delete;
  DictationHandler& operator=(const DictationHandler&) = delete;
  ~DictationHandler() override;

  // mojom::DictationHandler:
  void GetDictationLocales(GetDictationLocalesCallback callback) override;
  void SetDictationLocale(const std::string& locale) override;
  void OpenDictationSettings() override;

 private:
  const raw_ref<Profile> profile_;
  const raw_ref<const PrefService> local_state_;
  mojo::Receiver<mojom::DictationHandler> receiver_;
};

}  // namespace ai_chat

#endif  // BRAVE_BROWSER_UI_WEBUI_AI_CHAT_DICTATION_HANDLER_H_
