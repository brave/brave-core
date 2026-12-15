// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { useHistory } from 'react-router'

// Queries
import { useGetVisibleNetworksQuery } from '$wallet/common/slices/api.slice'

// Selectors
import { WalletSelectors } from '$wallet/common/selectors'
import { useSafeWalletSelector } from '$wallet/common/hooks/use-safe-selector'

// Types
import { CreateAccountOptionsType, WalletRoutes } from '$wallet/constants/types'

// Utils
import {
  CreateAccountOptions, //
} from '$wallet/options/create-account-options'
import { getLocale } from '$web-common/locale'

// Components
import { AccountType } from './components/account_type'
import {
  OnboardingContentLayout, //
} from '../components/onboarding_content_layout/onboarding_content_layout'

// Styled Components
import {
  Column,
  Row,
  Text,
  VerticalDivider,
} from '$wallet/components/shared/style'

export const OnboardingSelectHardwareWalletAccountType = () => {
  // Routing
  const history = useHistory()

  // Redux
  const isFilecoinLedgerEnabled = useSafeWalletSelector(
    WalletSelectors.isFilecoinLedgerEnabled,
  )
  const isBitcoinLedgerEnabled = useSafeWalletSelector(
    WalletSelectors.isBitcoinLedgerEnabled,
  )

  // Queries
  const { data: visibleNetworks = [] } = useGetVisibleNetworksQuery()

  const accountOptions = CreateAccountOptions({
    visibleNetworks,
    isFilecoinEnabled: isFilecoinLedgerEnabled,
    isBitcoinEnabled: isBitcoinLedgerEnabled,
    isZCashEnabled: false, // No zcash hardware accounts by now.
    isCardanoEnabled: false, // No cardano hardware accounts by now.
    isPolkadotEnabled: false, // No polkadot hardware accounts by now.
  })

  // Methods
  const onSelectAccountType = React.useCallback(
    (accountType: CreateAccountOptionsType) => () => {
      history.push(
        WalletRoutes.OnboardingHardwareWalletConnectSelectDevice.replace(
          ':accountTypeName?',
          accountType.name.toLowerCase(),
        ),
      )
    },
    [history],
  )

  return (
    <OnboardingContentLayout showBackButton={false}>
      <Column
        width='100%'
        justifyContent='center'
        alignItems='center'
        gap='32px'
      >
        <Row
          justifyContent='center'
          alignItems='center'
          maxWidth='460px'
        >
          <Text
            variant='heading.display3'
            textColor='primary'
          >
            {getLocale(
              S.BRAVE_WALLET_CONNECT_HARDWARE_WALLET_SELECT_BLOCKCHAIN,
            )}
          </Text>
        </Row>
        <Column width='100%'>
          {accountOptions.map((option, index) => {
            return (
              <React.Fragment key={option.name}>
                <AccountType
                  title={option.name}
                  description={option.description}
                  icons={option.chainIcons || []}
                  onClick={onSelectAccountType(option)}
                />
                {index !== accountOptions.length - 1 && <VerticalDivider />}
              </React.Fragment>
            )
          })}
        </Column>
      </Column>
    </OnboardingContentLayout>
  )
}
