/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as React from 'react'
import Button from '@brave/nala/react/button'
import Icon from '@brave/nala/react/icon'
import { formatString } from '$web-common/formatString'

import { useNewTabActions } from '../../context/new_tab_context'
import { getString } from '../../lib/strings'
import { Link } from '../common/link'

import { style } from './recap_widget.style'

// Renders a promotional widget linking to the Brave Shields recap page.
export function RecapWidget() {
  const actions = useNewTabActions()

  return (
    <div data-css-scope={style.scope}>
      <Button
        fab
        kind='plain-faint'
        size='small'
        className='close'
        onClick={() => actions.dismissRecapPromo()}
      >
        <Icon name='close' />
      </Button>
      <div className='graphic' />
      <div className='content'>
        <div className='title'>{getString(S.NEW_TAB_RECAP_PROMO_TITLE)}</div>
        <div className='text'>
          {formatString(getString(S.NEW_TAB_RECAP_PROMO_TEXT), {
            $1: (content) => <Link url='chrome://recap'>{content}</Link>,
          })}
        </div>
      </div>
    </div>
  )
}
