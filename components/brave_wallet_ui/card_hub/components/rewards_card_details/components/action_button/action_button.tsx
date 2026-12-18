// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Icon from '@brave/nala/react/icon'

// Styles
import { Button } from './action_buttion.style'
import { Column, Text } from '$wallet/components/shared/style'

interface Props {
  icon: string
  label: string
  onClick: () => void
  isDisabled?: boolean
}

export const ActionButton = (props: Props) => {
  const { icon, label, onClick, isDisabled } = props

  return (
    <Column gap='4px'>
      <Button
        size='large'
        onClick={onClick}
        fab
        isDisabled={isDisabled}
      >
        <Icon name={icon} />
      </Button>
      <Text
        variant='small.regular'
        textColor={isDisabled ? 'disabled' : 'primary'}
      >
        {label}
      </Text>
    </Column>
  )
}
