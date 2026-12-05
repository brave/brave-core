// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { Meta } from '@storybook/react'
import Button from '@brave/nala/react/button'
import Icon from '@brave/nala/react/icon'
import DictationSetupMenu from './dictation_setup_menu'
import styles from './style.module.scss'

export const _DictationSetupMenu = {
  args: { isDisabled: false },
  // In the composer tools, next to another tool button.
  render: (args: { isDisabled: boolean }) => (
    <form
      className={styles.form}
      style={{ width: 380 }}
    >
      <div className={styles.toolsContainer}>
        <div className={styles.tools}>
          <Button
            fab
            kind='plain-faint'
          >
            <Icon name='slash' />
          </Button>
          <DictationSetupMenu
            isDisabled={args.isDisabled}
            onOpenSettings={() => {}}
          />
        </div>
      </div>
    </form>
  ),
}

export default {
  title: 'AI Chat/DictationSetupMenu',
  component: DictationSetupMenu,
} as Meta<typeof DictationSetupMenu>
