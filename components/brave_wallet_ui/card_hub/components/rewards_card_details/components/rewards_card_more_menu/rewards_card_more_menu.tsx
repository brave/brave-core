// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Icon from '@brave/nala/react/icon'

// Types
import { WalletCardIds } from '$wallet/constants/types'

// Utils
import { getLocale } from '$web-common/locale'

// Queries
import { useGetIsRewardsCardFrozenQuery } from '$wallet/common/slices/api.slice'

// Components
import { BottomSheet } from '$wallet/components/shared/bottom_sheet/bottom_sheet'

// Styles
import { MenuButton } from './rewards_card_more_menu.style'
import { Column, Text } from '$wallet/components/shared/style'

interface Props {
  cardId: WalletCardIds
  isOpen: boolean
  onClose: () => void
  onFreezeOrUnfreezeCard: () => void
}

export const RewardsCardMoreMenu = (props: Props) => {
  const { cardId, isOpen, onClose, onFreezeOrUnfreezeCard } = props

  // Queries
  const { data: isFrozen = false } = useGetIsRewardsCardFrozenQuery(cardId)
  return (
    <BottomSheet
      isOpen={isOpen}
      onClose={onClose}
      title={getLocale(S.BRAVE_WALLET_BUTTON_MORE)}
    >
      <Column
        width='100%'
        padding='16px'
      >
        <MenuButton onClick={onFreezeOrUnfreezeCard}>
          <Icon name='disable-outline' />
          <Text
            variant='default.semibold'
            textColor='primary'
          >
            {getLocale(
              isFrozen
                ? S.BRAVE_WALLET_UNFREEZE_CARD
                : S.BRAVE_WALLET_FREEZE_CARD,
            )}
          </Text>
        </MenuButton>
        <MenuButton
          // Logic to open spending limit will be handled in a future PR.
          onClick={() => {}}
        >
          <Icon name='speed' />
          <Text
            variant='default.semibold'
            textColor='primary'
          >
            {getLocale(S.BRAVE_WALLET_SPENDING_LIMIT)}
          </Text>
        </MenuButton>
        <MenuButton
          // Logic to change card details will be handled in a future PR.
          onClick={() => {}}
        >
          <Icon name='refresh' />
          <Text
            variant='default.semibold'
            textColor='primary'
          >
            {getLocale(S.BRAVE_WALLET_CHANGE_CARD_DETAILS)}
          </Text>
        </MenuButton>
        <MenuButton
          // Logic to remove card from wallet will be handled in a future PR.
          onClick={() => {}}
        >
          <Icon name='trash' />
          <Text
            variant='default.semibold'
            textColor='primary'
          >
            {getLocale(S.BRAVE_WALLET_REMOVE_FROM_WALLET)}
          </Text>
        </MenuButton>
      </Column>
    </BottomSheet>
  )
}
