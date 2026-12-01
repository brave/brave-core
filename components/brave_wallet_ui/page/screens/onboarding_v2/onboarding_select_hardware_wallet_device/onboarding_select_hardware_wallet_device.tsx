// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { Redirect, useHistory, useParams } from 'react-router'

// Queries
import { useGetVisibleNetworksQuery } from '$wallet/common/slices/api.slice'

// Selectors
import { useSafeWalletSelector } from '$wallet/common/hooks/use-safe-selector'
import { WalletSelectors } from '$wallet/common/selectors'

// Utils
import { BraveWallet, WalletRoutes } from '$wallet/constants/types'
import {
  CreateAccountOptions, //
} from '$wallet/options/create-account-options'
import { getLocale } from '$web-common/locale'

// Components
import {
  OnboardingContentLayout, //
} from '../components/onboarding_content_layout/onboarding_content_layout'
import {
  HardwareWalletConnect, //
} from '$wallet/components/desktop/hardware-wallet-connect/hardware_wallet_connect'

// Styled Components
import { Column, Row, Text } from '$wallet/components/shared/style'

interface Params {
  accountTypeName: string
}

export const OnboardingSelectWalletDevice = () => {
  // Routing
  const { accountTypeName } = useParams<Params>()
  const history = useHistory()

  // Queries
  const { data: visibleNetworks = [] } = useGetVisibleNetworksQuery()

  // Redux
  const isFilecoinLedgerEnabled = useSafeWalletSelector(
    WalletSelectors.isFilecoinLedgerEnabled,
  )
  const isBitcoinLedgerEnabled = useSafeWalletSelector(
    WalletSelectors.isBitcoinLedgerEnabled,
  )

  const accountOptions = CreateAccountOptions({
    visibleNetworks,
    isFilecoinEnabled: isFilecoinLedgerEnabled,
    isBitcoinEnabled: isBitcoinLedgerEnabled,
    isZCashEnabled: false, // No zcash hardware accounts for now.
    isCardanoEnabled: false, // No cardano hardware accounts for now.
    isPolkadotEnabled: false, // No polkadot hardware accounts for now.
  })

  // State
  const [selectedHardwareWallet, setSelectedHardwareWallet] =
    React.useState<BraveWallet.HardwareVendor>()

  // Computed
  const selectedAccountType =
    accountTypeName !== ''
      ? accountOptions.find((option) => {
          return option.name.toLowerCase() === accountTypeName?.toLowerCase()
        })
      : undefined

  if (!selectedAccountType) {
    return <Redirect to={WalletRoutes.OnboardingHardwareWalletConnect} />
  }

  const pageTitle = selectedHardwareWallet
    ? getLocale(S.BRAVE_WALLET_AUTHORIZE_HARDWARE_WALLET)
    : getLocale(S.BRAVE_WALLET_CONNECT_HARDWARE_TITLE)

  return (
    <OnboardingContentLayout>
      <Column width='100%'>
        <Row
          justifyContent='center'
          alignItems='center'
          maxWidth='460px'
          margin='0px 0px 32px 0px'
        >
          <Text
            variant='heading.display3'
            textColor='primary'
          >
            {pageTitle}
          </Text>
        </Row>
        <HardwareWalletConnect
          isOnboarding={true}
          selectedAccountType={selectedAccountType}
          onSelectVendor={setSelectedHardwareWallet}
          onSuccess={() => history.push(WalletRoutes.OnboardingComplete)}
        />
      </Column>
    </OnboardingContentLayout>
  )
}
