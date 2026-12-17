// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './appearance_page_test-chromium.js'

import type {CrButtonElement} from 'chrome://resources/cr_elements/cr_button/cr_button.js'
import type {CrInputElement} from 'chrome://resources/cr_elements/cr_input/cr_input.js'
import {sendWithPromise} from 'chrome://resources/js/cr.js'
import type {SettingsToggleButtonElement} from 'chrome://settings/settings.js'
import {PrefService} from 'chrome://settings/settings.js'
import {assertDeepEquals, assertEquals, assertFalse, assertTrue} from 'chrome://webui-test/chai_assert.js'
import {eventToPromise, microtasksFinished, whenCheck} from 'chrome://webui-test/test_util.js'

// Brave removes upstream's Ctrl+Tab MRU toggle with a lit_mangler, since its own
// Content-page toggle drives the same browser.ctrl_tab_mru pref. Check the
// result, as the override applies silently if upstream moves the row.
suite('BraveAppearancePage', () => {
  test('upstream ctrl+tab MRU toggle is removed', async () => {
    const page = document.createElement('settings-appearance-page')
    document.body.appendChild(page)
    await microtasksFinished()

    // Brave's own section, so an unrendered page can't pass the check below.
    assertTrue(
      !!page.shadowRoot.querySelector('settings-brave-appearance-toolbar'))
    assertFalse(!!page.shadowRoot.querySelector('#ctrlTabMru'))
  })

  test('night mode toggle sits below the theme row', async () => {
    document.body.replaceChildren()
    const page = document.createElement('settings-appearance-page')
    document.body.appendChild(page)
    await microtasksFinished()

    const toggle = page.shadowRoot.querySelector<SettingsToggleButtonElement>(
      '#forceDarkMode')
    assertTrue(!!toggle)
    assertEquals(
      'webkit.webprefs.force_dark_mode_enabled', toggle.getAttribute('pref-key'))
    assertEquals('themeRow', toggle.previousElementSibling?.id)
    assertTrue(toggle.classList.contains('hr'))
  })

  test('night mode excluded sites row follows the toggle', async () => {
    const kForceDarkModePref = 'webkit.webprefs.force_dark_mode_enabled'
    const prefs = PrefService.getInstance()
    await prefs.whenInitialized()

    // PrefService updates its cache right away, but the browser's change
    // notification can arrive after setPrefValue() resolves. Wait for it, so a
    // late notification of the previous value can't flip the row back.
    const setForceDarkMode = async (value: boolean) => {
      if (prefs.getPref<boolean>(kForceDarkModePref).value === value) {
        return
      }
      const notified = new Promise<void>((resolve) => {
        const listener = (changed: chrome.settingsPrivate.PrefObject[]) => {
          if (changed.some((pref) => pref.key === kForceDarkModePref &&
                                     pref.value === value)) {
            chrome.settingsPrivate.onPrefsChanged.removeListener(listener)
            resolve()
          }
        }
        chrome.settingsPrivate.onPrefsChanged.addListener(listener)
      })
      assertTrue(await prefs.setPrefValue(kForceDarkModePref, value))
      await notified
      await microtasksFinished()
    }

    await setForceDarkMode(false)
    document.body.replaceChildren()
    const page = document.createElement('settings-appearance-page')
    document.body.appendChild(page)
    await microtasksFinished()

    const row = page.shadowRoot.querySelector<HTMLElement>(
      '#nightModeExclusionsRow')
    assertTrue(!!row)
    assertEquals('forceDarkMode', row.previousElementSibling?.id)
    assertTrue(row.hidden)

    await setForceDarkMode(true)
    assertFalse(row.hidden)

    await setForceDarkMode(false)
    assertTrue(row.hidden)
  })

  test('night mode excluded sites page adds and removes hosts', async () => {
    document.body.replaceChildren()
    const page =
        document.createElement('settings-brave-night-mode-exclusions-page')
    document.body.appendChild(page)
    await microtasksFinished()

    // MutationObserver accepts the shadow root, though whenCheck() is typed for
    // elements.
    const root = page.shadowRoot as unknown as HTMLElement
    const getSites = () =>
        Array.from(root.querySelectorAll('.site-host'),
                   (el) => el.textContent.trim())
    await whenCheck(root, () => !!root.querySelector('#noSitesAdded'))

    root.querySelector<HTMLElement>('#addButton')!.click()
    await microtasksFinished()
    const input = root.querySelector<CrInputElement>('#input')
    const submit = root.querySelector<CrButtonElement>('#submitButton')
    assertTrue(!!input)
    assertTrue(!!submit)
    assertTrue(submit.disabled)

    input.value = 'chrome://settings'
    await whenCheck(input, () => input.invalid)
    assertTrue(submit.disabled)

    // The typed site is reduced to its host.
    const validInput = 'https://mail.example.com/inbox?x=1'
    input.value = validInput
    await whenCheck(submit, () => !submit.disabled)
    assertFalse(input.invalid)
    assertTrue(root.querySelector('#preview')!.textContent.includes(
        'mail.example.com'))

    // Changing the text disables Add and hides the preview until the new text
    // is validated.
    input.value = 'chrome://settings'
    await microtasksFinished()
    assertTrue(submit.disabled)
    assertFalse(!!root.querySelector('#preview'))
    await whenCheck(input, () => input.invalid)

    input.value = validInput
    await whenCheck(submit, () => !submit.disabled)
    assertFalse(input.invalid)

    // Enter in the input submits, like clicking Add.
    input.dispatchEvent(new KeyboardEvent(
        'keypress', {key: 'Enter', bubbles: true, composed: true}))
    await whenCheck(root, () => getSites().length === 1)
    assertDeepEquals(['mail.example.com'], getSites())
    assertFalse(!!root.querySelector('#addDialog'))

    root.querySelector<HTMLElement>('.remove-button')!.click()
    await whenCheck(root, () => !!root.querySelector('#noSitesAdded'))
    assertDeepEquals([], getSites())
  })
})

// On macOS the tab strip can't be switched while the window is fullscreen, so
// the "Use vertical tabs" toggle asks the browser to switch once fullscreen is
// exited. BraveAppearanceTabsFullscreenWebUITest enters fullscreen before this
// suite runs and checks the toast and the switch afterwards.
suite('BraveAppearanceTabsFullscreen', () => {
  test('vertical tabs toggle defers the switch', async () => {
    await PrefService.getInstance().whenInitialized()
    document.body.replaceChildren()
    const tabs = document.createElement('settings-brave-appearance-tabs')
    document.body.appendChild(tabs)
    // Resolves after the page's own request, so the page also knows that the
    // tab strip can't be switched now.
    assertFalse(
        await sendWithPromise<boolean>('getIsVerticalTabsToggleEnabled'))
    await microtasksFinished()

    const toggle = tabs.shadowRoot!.querySelector<SettingsToggleButtonElement>(
        'settings-toggle-button.first')
    assertTrue(!!toggle)
    assertFalse(toggle.checked)

    const changed = eventToPromise('settings-boolean-control-change', toggle)
    toggle.click()
    await changed
    // The switch is applied later, so the toggle keeps its current value.
    assertFalse(toggle.checked)
  })
})
