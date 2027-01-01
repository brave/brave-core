// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Icon from '@brave/nala/react/icon'
import { useHistory } from 'react-router-dom'

// Types
import { WalletCardIds, WalletRoutes } from '$wallet/constants/types'

// Constants
import { LOCAL_STORAGE_KEYS } from '$wallet/common/constants/local-storage-keys'

// Options
import { WalletCardOptions } from '$wallet/options/wallet-card-options'

// Utils
import { getLocale } from '$web-common/locale'
import { emptyRewardsInfo } from '$wallet/common/async/base-query-cache'

// Queries
import { useGetRewardsInfoQuery } from '$wallet/common/slices/api.slice'

// Hooks
import { useLocalStorage } from '$wallet/common/hooks/use_local_storage'
import { useCardHubTransition } from './hooks/use_card_hub_transition'

// Components
import { Crypto } from './cards/crypto/crypto'
import { Rewards } from './cards/rewards/rewards'
import { RewardsCard } from './cards/rewards_card/rewards_card'
import { HubMenu } from './components/hub_menu/hub_menu'
import { Settings } from './components/settings/settings'
import { HideCardPopup } from './components/hide_card_popup/hide_card_popup'
import { RewardsCardDetails } from './components/rewards_card_details/rewards_card_details'
import { VerifyRewardsCard } from './components/verify_rewards_card/verify_rewards_card'

// Styles
import {
  CardStack,
  FabButton,
  HubChrome,
  ScreenPane,
  StackItem,
  WalletLogo,
  Wrapper,
} from './card_hub.style'
import { Column, Row } from '$wallet/components/shared/style'

const walletCardComponents: Record<
  WalletCardIds,
  React.ComponentType<{
    cardId: WalletCardIds
    onHide?: () => void
    onClick?: () => void
    locked?: boolean
  }>
> = {
  crypto: Crypto,
  'brave-rewards': Rewards,
  'brave-rewards-card': RewardsCard,
}

export const CardHub = () => {
  // State
  const [showSettings, setShowSettings] = React.useState(false)
  const [hidingCard, setHidingCard] = React.useState<WalletCardIds>()

  // Local Storage
  const [filteredOutWalletCards] = useLocalStorage<WalletCardIds[]>(
    LOCAL_STORAGE_KEYS.FILTERED_OUT_WALLET_CARDS,
    [],
  )

  // Computed
  const visibleCards = WalletCardOptions.filter((option) => {
    return !filteredOutWalletCards.includes(option.id)
  })
  const visibleCardIds = React.useMemo(() => {
    return WalletCardOptions.filter((option) => {
      return !filteredOutWalletCards.includes(option.id)
    }).map((option) => option.id)
  }, [filteredOutWalletCards])

  // Hooks
  const {
    selectedCardId,
    detailsOpen,
    isClosingDetails,
    isEnteringHub,
    isStackAnimating,
    wrapperRef,
    detailsSlotRef,
    setStackItemRef,
    onOpenCardDetails,
    onBackFromDetails,
    onEnterHub,
  } = useCardHubTransition(visibleCardIds)

  const history = useHistory()

  // Queries
  const { data: { isRewardsCardVerified } = emptyRewardsInfo } =
    useGetRewardsInfoQuery()

  const selectedCardTitle = selectedCardId
    ? getLocale(
        WalletCardOptions.find((option) => option.id === selectedCardId)?.label
          ?? '',
      )
    : ''

  // Methods
  const onClickCard = (cardId: WalletCardIds) => {
    if (cardId === 'crypto') {
      history.push(WalletRoutes.Portfolio)
      return
    }
    onOpenCardDetails(cardId)
  }

  const onOpenNotifications = () => {
    // Will nav to notifications in the future
    alert('Open notifications')
  }

  const onBackFromScreen = () => {
    onEnterHub()
    setShowSettings(false)
  }

  return (
    <Wrapper
      ref={wrapperRef}
      $clip={isStackAnimating}
      justifyContent='flex-start'
      alignItems='center'
      width='100%'
      height='100%'
    >
      {showSettings && !selectedCardId && (
        <ScreenPane>
          <Settings onBack={onBackFromScreen} />
        </ScreenPane>
      )}
      <HubChrome $inactive={detailsOpen || showSettings}>
        <Row
          padding='24px'
          justifyContent='space-between'
          alignItems='center'
          width='100%'
        >
          <FabButton onClick={onOpenNotifications}>
            <Icon name='notification-dot' />
          </FabButton>
          <WalletLogo />
          <HubMenu onOpenSettings={() => setShowSettings(true)} />
        </Row>
      </HubChrome>
      <Column
        width='100%'
        padding='0 16px 16px 16px'
      >
        <CardStack $frozen={!!selectedCardId || isEnteringHub}>
          {visibleCards.map((option) => {
            const Card = walletCardComponents[option.id]
            const isSelected = selectedCardId === option.id
            return (
              <StackItem
                key={option.id}
                ref={setStackItemRef(option.id)}
                $faded={detailsOpen && !isSelected}
                data-selected={detailsOpen && isSelected}
                data-returning={
                  isEnteringHub || (isClosingDetails && !isSelected)
                }
              >
                <Card
                  cardId={option.id}
                  locked={!!selectedCardId || isEnteringHub}
                  onHide={
                    selectedCardId || isEnteringHub
                      ? undefined
                      : () => setHidingCard(option.id)
                  }
                  onClick={
                    selectedCardId || isEnteringHub
                      ? undefined
                      : () => onClickCard(option.id)
                  }
                />
              </StackItem>
            )
          })}
        </CardStack>
      </Column>
      {isRewardsCardVerified ? (
        <RewardsCardDetails
          cardId={selectedCardId}
          title={selectedCardTitle}
          visible={detailsOpen}
          slotRef={detailsSlotRef}
          onBack={onBackFromDetails}
        />
      ) : (
        <VerifyRewardsCard
          visible={detailsOpen}
          slotRef={detailsSlotRef}
          onBack={onBackFromDetails}
        />
      )}
      <HideCardPopup
        card={hidingCard}
        isOpen={!!hidingCard}
        onClose={() => setHidingCard(undefined)}
      />
    </Wrapper>
  )
}
