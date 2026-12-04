// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_AI_CHAT_AI_CHAT_BROWSERTEST_UTIL_H_
#define BRAVE_BROWSER_AI_CHAT_AI_CHAT_BROWSERTEST_UTIL_H_

class BrowserWindowInterface;

namespace ai_chat {

class ModelService;

ModelService* GetModelServiceForBrowserTest(BrowserWindowInterface* browser);

}  // namespace ai_chat

#endif  // BRAVE_BROWSER_AI_CHAT_AI_CHAT_BROWSERTEST_UTIL_H_
