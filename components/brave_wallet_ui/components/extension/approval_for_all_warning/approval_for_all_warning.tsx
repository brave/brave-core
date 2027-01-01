// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Icon from '@brave/nala/react/icon'

// Utils
import { reduceAddress } from '../../../utils/reduce-address'
import { formatLocale, getLocale } from '../../../../common/locale'

// Hooks
import { useDisabledDelay } from '../../../common/hooks/use_disabled_delay'

// Styled Components
import {
  Header,
  Title,
  Description,
  Backdrop,
  Warning,
  Button,
  ConfirmButton,
} from './approval_for_all_warning.style'
import { Column, Row } from '../../shared/style'

interface Props {
  onConfirm: () => void
  onReject: () => void
  address: string
}

export function ApprovalForAllWarning(props: Props) {
  const { onConfirm, onReject, address } = props
  const isConfirmDelayed = useDisabledDelay(address)

  const onClickConfirm = () => {
    if (isConfirmDelayed) {
      return
    }
    onConfirm()
  }

  const description = formatLocale(
    S.BRAVE_WALLET_APPROVAL_FOR_ALL_FINAL_WARNING_DESCRIPTION,
    {
      $1: <b>{reduceAddress(address)}</b>,
    },
  )

  return (
    <Backdrop>
      <Warning
        padding='24px'
        justifyContent='space-between'
        width='100%'
      >
        <Row justifyContent='flex-start'>
          <Header textColor='primary'>
            {getLocale(S.BRAVE_WALLET_WARNING)}
          </Header>
        </Row>
        <Column
          width='100%'
          padding='72px 0px'
          gap='10px'
        >
          <Icon name='warning-circle-filled' />
          <Title textColor='primary'>
            {getLocale(S.BRAVE_WALLET_APPROVAL_FOR_ALL_FINAL_WARNING_TITLE)}
          </Title>
          <Description textColor='primary'>{description}</Description>
        </Column>
        <Column
          width='100%'
          gap='16px'
        >
          <Button onClick={onReject}>
            {getLocale(S.BRAVE_WALLET_TRANSACTION_CANCEL)}
          </Button>
          <ConfirmButton
            onClick={onClickConfirm}
            disabled={isConfirmDelayed}
            isDisabled={isConfirmDelayed}
            kind='plain-faint'
          >
            {getLocale(S.BRAVE_WALLET_CONFIRM_ANYWAY)}
          </ConfirmButton>
        </Column>
      </Warning>
    </Backdrop>
  )
}
