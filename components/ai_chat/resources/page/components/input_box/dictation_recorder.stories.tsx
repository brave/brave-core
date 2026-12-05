// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { Meta } from '@storybook/react'
import DictationRecorder from './dictation_recorder'
import styles from './style.module.scss'

export const _DictationRecorder = {
  // True after done, until the last words came.
  args: { isFinishing: false },
  render: (args: { isFinishing: boolean }) => (
    <form
      className={styles.form}
      style={{ width: 380 }}
    >
      <div className={styles.inputBody}>
        <DictationRecorder
          isFinishing={args.isFinishing}
          onCancel={() => {}}
          onDone={() => {}}
        />
      </div>
    </form>
  ),
}

export default {
  title: 'AI Chat/DictationRecorder',
  component: DictationRecorder,
} as Meta<typeof DictationRecorder>
