// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Icon from '@brave/nala/react/icon'

// Utils
import { getLocale } from '$web-common/locale'

// Components
import { ScreenPane } from '../../card_hub.style'
import { Header } from '../header/header'

// Styles
import { Column, Row, Text } from '$wallet/components/shared/style'
import {
  BackingLink,
  BackingLinkText,
  Chevron,
  MethodButton,
  MethodIcon,
} from './add_funds.style'

interface Props {
  onClose: () => void
}

export const AddFunds = (props: Props) => {
  const { onClose } = props

  // State
  // The selected method is used to determine which page to navigate to.
  // Will build these pages in future PRs.
  const [selectedMethod, setSelectedMethod] = React.useState<
    'card' | 'crypto' | null
  >(null)

  // Methods
  const onBack = React.useCallback(() => {
    if (selectedMethod) {
      setSelectedMethod(null)
      return
    }
    onClose()
  }, [selectedMethod, onClose])

  return (
    <ScreenPane>
      <Header
        title={getLocale(S.BRAVE_WALLET_ADD_FUNDS)}
        onBack={onBack}
      />
      <Column
        width='100%'
        padding='16px'
        gap='24px'
        alignItems='center'
      >
        <Column
          gap='4px'
          alignItems='center'
        >
          <Text
            variant='heading.h3'
            textColor='primary'
          >
            {getLocale(S.BRAVE_WALLET_ADD_FUNDS_CHOOSE_METHOD)}
          </Text>
          <Text
            variant='default.regular'
            textColor='secondary'
          >
            {getLocale(S.BRAVE_WALLET_ADD_FUNDS_DESCRIPTION)}
          </Text>
          <BackingLink
            onClick={() => {
              // In a future PR, we will build out the what backs balance page
              // and navigate to it here.
            }}
          >
            <BackingLinkText variant='default.regular'>
              {getLocale(S.BRAVE_WALLET_ADD_FUNDS_WHAT_BACKS_BALANCE)}
            </BackingLinkText>
          </BackingLink>
        </Column>
        <Column
          width='100%'
          gap='8px'
        >
          <MethodButton onClick={() => setSelectedMethod('card')}>
            <Row
              gap='12px'
              justifyContent='flex-start'
              width='unset'
            >
              <MethodIcon>
                <Icon name='credit-card' />
              </MethodIcon>
              <Column alignItems='flex-start'>
                <Text
                  variant='default.semibold'
                  textColor='primary'
                  textAlign='left'
                >
                  {getLocale(S.BRAVE_WALLET_ADD_FUNDS_WITH_CARD)}
                </Text>
                <Text
                  variant='small.regular'
                  textColor='tertiary'
                  textAlign='left'
                >
                  {getLocale(S.BRAVE_WALLET_ADD_FUNDS_WITH_CARD_DESCRIPTION)}
                </Text>
              </Column>
            </Row>
            <Chevron name='carat-right' />
          </MethodButton>
          <MethodButton onClick={() => setSelectedMethod('crypto')}>
            <Row
              gap='12px'
              justifyContent='flex-start'
              width='unset'
            >
              <MethodIcon>
                <Icon name='coins' />
              </MethodIcon>
              <Column alignItems='flex-start'>
                <Text
                  variant='default.semibold'
                  textColor='primary'
                  textAlign='left'
                >
                  {getLocale(S.BRAVE_WALLET_ADD_FUNDS_WITH_CRYPTO)}
                </Text>
                <Text
                  variant='small.regular'
                  textColor='tertiary'
                  textAlign='left'
                >
                  {getLocale(S.BRAVE_WALLET_ADD_FUNDS_WITH_CRYPTO_DESCRIPTION)}
                </Text>
              </Column>
            </Row>
            <Chevron name='carat-right' />
          </MethodButton>
        </Column>
      </Column>
    </ScreenPane>
  )
}
