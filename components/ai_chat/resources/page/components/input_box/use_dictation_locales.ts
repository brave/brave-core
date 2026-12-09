/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// <if expr="is_desktop">
import * as React from 'react'
import { useAIChat } from '../../state/ai_chat_context'
// </if>

// The dictation locales that the browser gives to the composer. Only desktop
// dictates into the input box, because Brave has on-device speech recognition
// only there, and only desktop binds DictationHandler. On Android and iOS this
// gives no locale. Their own mic button sends the speech as a message.
export function useDictationLocales() {
  // The locales that dictation can use now, in the order of the menu.
  let locales: string[] = []
  // The locale to dictate in. Empty when dictation is not available.
  let selectedLocale = ''
  // Whether Brave can download a speech model that serves more locales.
  let canDownloadMoreLocales = false
  // <if expr="is_desktop">
  const { api } = useAIChat()
  const dictationLocales = api.useGetDictationLocalesData()
  // Dictation also needs the Web Speech API in the page.
  if (window.SpeechRecognition) {
    locales = dictationLocales.locales
    selectedLocale = dictationLocales.selectedLocale
    canDownloadMoreLocales = dictationLocales.canDownloadMoreLocales
  }

  // The user can choose a speech model in Settings while Leo is open.
  React.useEffect(() => {
    const refresh = () => api.getDictationLocales.invalidate()
    window.addEventListener('focus', refresh)
    return () => window.removeEventListener('focus', refresh)
  }, [api])
  // </if>

  return {
    locales,
    selectedLocale,
    canDownloadMoreLocales,
    // Asks the browser for the locales again.
    refresh: () => {
      // <if expr="is_desktop">
      api.getDictationLocales.invalidate()
      // </if>
    },
    // Saves `locale` as the user's choice, and uses it from the next session.
    selectLocale: (locale: string) => {
      // <if expr="is_desktop">
      api.dictationHandler.setDictationLocale(locale)
      api.getDictationLocales.update({ selectedLocale: locale })
      // </if>
    },
    // Opens the setting of the on-device speech model.
    openSettings: () => {
      // <if expr="is_desktop">
      api.dictationHandler.openDictationSettings()
      // </if>
    },
  }
}
