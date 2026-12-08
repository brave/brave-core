// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Button from '@brave/nala/react/button'
import ButtonMenu from '@brave/nala/react/buttonMenu'
import Icon from '@brave/nala/react/icon'
import * as React from 'react'
import { getLocale } from '$web-common/locale'
import styles from './dictation_menu.module.scss'

// The mic while no speech model on the device serves dictation. It opens a
// menu that leads to the setting of the model.
export default function DictationSetupMenu(props: {
  isDisabled: boolean
  onOpenSettings: () => void
}) {
  return (
    <ButtonMenu positionStrategy='fixed'>
      <div
        slot='anchor-content'
        className={styles.anchor}
      >
        <Button
          fab
          kind='plain-faint'
          isDisabled={props.isDisabled}
          title={getLocale(S.AI_CHAT_USE_MICROPHONE_BUTTON_LABEL)}
          data-testid='dictation-setup-button'
        >
          <Icon name='microphone' />
        </Button>
      </div>
      <leo-menu-item
        onClick={props.onOpenSettings}
        data-testid='dictation-setup-item'
      >
        <div className={styles.item}>
          <span>{getLocale(S.AI_CHAT_DICTATION_SET_UP_LABEL)}</span>
          <Icon name='launch' />
        </div>
      </leo-menu-item>
    </ButtonMenu>
  )
}
