/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Sends one message to the test for each call to this TTS engine.
chrome.ttsEngine.onSpeak.addListener((utterance) => {
  chrome.test.sendMessage(`speak:${utterance}`);
});
chrome.ttsEngine.onPause.addListener(() => {
  chrome.test.sendMessage('pause');
});
chrome.ttsEngine.onResume.addListener(() => {
  chrome.test.sendMessage('resume');
});
chrome.ttsEngine.onStop.addListener(() => {
  chrome.test.sendMessage('stop');
});
chrome.ttsEngine.onInstallLanguageRequest.addListener((requestor, lang) => {
  chrome.test.sendMessage(`install:${lang}`);
});
chrome.ttsEngine.onUninstallLanguageRequest.addListener((requestor, lang) => {
  chrome.test.sendMessage(`uninstall:${lang}`);
});
chrome.ttsEngine.onLanguageStatusRequest.addListener((requestor, lang) => {
  chrome.test.sendMessage(`status:${lang}`);
});
chrome.test.sendMessage('ready');
