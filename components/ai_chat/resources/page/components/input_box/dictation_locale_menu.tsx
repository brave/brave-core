// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Button from '@brave/nala/react/button'
import ButtonMenu from '@brave/nala/react/buttonMenu'
import Icon from '@brave/nala/react/icon'
import * as React from 'react'
import classnames from '$web-common/classnames'
import { getLocale } from '$web-common/locale'
import styles from './dictation_menu.module.scss'

// The locale table uses es-US for all Latin American Spanish.
const NAME_TAGS: Record<string, string> = { 'es-US': 'es-419' }

function capitalize(name: string, locale?: string) {
  return name.charAt(0).toLocaleUpperCase(locale) + name.slice(1)
}

// The name of each of `locales` in the UI language, such as "German", and in
// its own language, such as "Deutsch", English first, then by name. A name has
// a region only when another locale has the same language. `nativeName` is
// undefined when it is the same as `name`. With no `uiLocale`, the UI language
// is the browser's.
export function getLocaleNames(locales: string[], uiLocale?: string) {
  const languages = locales.map((locale) => new Intl.Locale(locale).language)
  const options = { type: 'language', languageDisplay: 'standard' } as const
  const uiNames = new Intl.DisplayNames(uiLocale, options)
  const items = locales.map((locale, i) => {
    const hasVariant = languages.some(
      (language, j) => j !== i && language === languages[i],
    )
    const tag = hasVariant ? (NAME_TAGS[locale] ?? locale) : languages[i]
    const name = capitalize(uiNames.of(tag) ?? locale, uiLocale)
    const nativeName = capitalize(
      new Intl.DisplayNames([locale], options).of(tag) ?? locale,
      locale,
    )
    return {
      locale,
      name,
      nativeName: nativeName === name ? undefined : nativeName,
    }
  })
  const isEnglish = (locale: string) =>
    Number(new Intl.Locale(locale).language === 'en')
  const collator = new Intl.Collator(uiLocale)
  return items.sort(
    (a, b) =>
      isEnglish(b.locale) - isEnglish(a.locale)
      || collator.compare(a.name, b.name),
  )
}

// Selects the locale of the next dictation session. When another speech model
// serves more locales, the last item opens the setting of the model.
export default function DictationLocaleMenu(props: {
  locales: string[]
  selectedLocale: string
  canDownloadMoreLocales: boolean
  isDisabled: boolean
  onSelect: (locale: string) => void
  onOpenSettings: () => void
}) {
  // The composer renders again on each keystroke, so the names are made only
  // when the locales change.
  const items = React.useMemo(
    () => getLocaleNames(props.locales),
    [props.locales],
  )
  const [isOpen, setIsOpen] = React.useState(false)
  return (
    <ButtonMenu
      positionStrategy='fixed'
      isOpen={isOpen}
      onChange={(e) => setIsOpen(e.isOpen)}
    >
      <div
        slot='anchor-content'
        className={styles.anchor}
      >
        <Button
          fab
          size='small'
          kind='plain-faint'
          isDisabled={props.isDisabled}
          title={getLocale(S.AI_CHAT_DICTATION_LANGUAGE_BUTTON_LABEL)}
          data-testid='dictation-locale-button'
        >
          <Icon
            name='carat-down'
            className={classnames({
              [styles.anchorButtonIcon]: true,
              [styles.anchorButtonIconOpen]: isOpen,
            })}
          />
        </Button>
      </div>
      {items.map(({ locale, name, nativeName }) => {
        const isSelected = locale === props.selectedLocale
        return (
          <leo-menu-item
            key={locale}
            aria-selected={isSelected ? 'true' : null}
            onClick={() => props.onSelect(locale)}
            data-testid={`dictation-locale-item-${locale}`}
          >
            <div className={styles.item}>
              <span>{name}</span>
              <span className={styles.end}>
                {nativeName && (
                  <span
                    className={styles.nativeName}
                    lang={locale}
                    dir='auto'
                  >
                    {nativeName}
                  </span>
                )}
                {isSelected && (
                  <Icon
                    className={styles.check}
                    name='check-normal'
                  />
                )}
              </span>
            </div>
          </leo-menu-item>
        )
      })}
      {props.canDownloadMoreLocales && (
        <leo-menu-item
          onClick={props.onOpenSettings}
          data-testid='dictation-more-languages-item'
        >
          <div className={styles.item}>
            <span>{getLocale(S.AI_CHAT_DICTATION_MORE_LANGUAGES_LABEL)}</span>
            <Icon name='launch' />
          </div>
        </leo-menu-item>
      )}
    </ButtonMenu>
  )
}
