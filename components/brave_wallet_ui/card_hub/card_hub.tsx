// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Icon from '@brave/nala/react/icon'
import { useHistory } from 'react-router-dom'

// Types
import {
  AutofillCardSummary,
  WalletCardIds,
  WalletRoutes,
} from '$wallet/constants/types'

// Constants
import { LOCAL_STORAGE_KEYS } from '$wallet/common/constants/local-storage-keys'

// Options
import { WalletCardOptions } from '$wallet/options/wallet-card-options'

// Utils
import { getLocale } from '$web-common/locale'
import { emptyRewardsInfo } from '$wallet/common/async/base-query-cache'

// Queries
import {
  useGetAutofillCardsQuery,
  useGetRewardsInfoQuery,
} from '$wallet/common/slices/api.slice'

// Hooks
import { useLocalStorage } from '$wallet/common/hooks/use_local_storage'
import { useCardHubTransition } from './hooks/use_card_hub_transition'

// Components
import { Crypto } from './cards/crypto/crypto'
import { Rewards } from './cards/rewards/rewards'
import { RewardsCard } from './cards/rewards_card/rewards_card'
import { AutofillCard } from './cards/autofill_card/autofill_card'
import { AutofillCardDetails } from './components/autofill_card_details/autofill_card_details'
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

const HubCard = ({
  cardId,
  ...props
}: {
  cardId: WalletCardIds
  onHide?: () => void
  onClick?: () => void
  locked?: boolean
}) => {
  const Card = walletCardComponents[cardId]
  return (
    <Card
      cardId={cardId}
      {...props}
    />
  )
}

type VisibleCard =
  | {
      kind: 'wallet'
      id: WalletCardIds
    }
  | {
      kind: 'autofill'
      id: string
      card: AutofillCardSummary
    }

export const CardHub = () => {
  // State
  const [showSettings, setShowSettings] = React.useState(false)
  const [hidingCard, setHidingCard] = React.useState<string>()

  // Local Storage
  const [filteredOutWalletCards] = useLocalStorage<string[]>(
    LOCAL_STORAGE_KEYS.FILTERED_OUT_WALLET_CARDS,
    [],
  )

  // Queries
  const { data: autofillCards = [] } = useGetAutofillCardsQuery()
  const { data: { isRewardsCardVerified } = emptyRewardsInfo } =
    useGetRewardsInfoQuery()

  // Computed
  const visibleCards = React.useMemo(() => {
    const walletCards: VisibleCard[] = WalletCardOptions.filter((option) => {
      return !filteredOutWalletCards.includes(option.id)
    }).map((option) => ({ kind: 'wallet', id: option.id }))

    const savedCards: VisibleCard[] = autofillCards.map((card) => ({
      kind: 'autofill',
      id: card.id,
      card,
    }))

    return [...savedCards, ...walletCards]
  }, [autofillCards, filteredOutWalletCards])
  const visibleCardIds = React.useMemo(() => {
    return visibleCards.map((card) => card.id)
  }, [visibleCards])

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

  const selectedAutofillCard = visibleCards.find((item) => {
    return item.kind === 'autofill' && item.id === selectedCardId
  })
  const selectedWalletCard = visibleCards.find((item) => {
    return item.kind === 'wallet' && item.id === selectedCardId
  })
  const walletDetailsOpen = detailsOpen && !selectedAutofillCard

  // Saved cards render their own "Card details" title. Their ids are not
  // wallet card ids, so looking them up here would call getLocale('').
  const selectedCardLabel = selectedWalletCard
    ? WalletCardOptions.find((option) => option.id === selectedWalletCard.id)
        ?.label
    : undefined
  const selectedCardTitle = selectedCardLabel
    ? getLocale(selectedCardLabel)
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
          {visibleCards.map((item) => {
            const isSelected = selectedCardId === item.id
            const locked = !!selectedCardId || isEnteringHub
            const onHide = locked ? undefined : () => setHidingCard(item.id)
            return (
              <StackItem
                key={item.id}
                ref={setStackItemRef(item.id)}
                $faded={detailsOpen && !isSelected}
                data-compact={item.kind === 'autofill' ? 'true' : undefined}
                data-selected={detailsOpen && isSelected}
                data-returning={
                  isEnteringHub || (isClosingDetails && !isSelected)
                }
              >
                {item.kind === 'autofill' ? (
                  <AutofillCard
                    card={item.card}
                    expanded={isSelected}
                    detailsOpen={isSelected && detailsOpen}
                    locked={locked}
                    onClick={
                      locked ? undefined : () => onOpenCardDetails(item.id)
                    }
                  />
                ) : (
                  <HubCard
                    cardId={item.id}
                    locked={locked}
                    onHide={onHide}
                    onClick={locked ? undefined : () => onClickCard(item.id)}
                  />
                )}
              </StackItem>
            )
          })}
        </CardStack>
      </Column>
      {selectedAutofillCard && selectedAutofillCard.kind === 'autofill' && (
        <AutofillCardDetails
          visible={detailsOpen}
          slotRef={detailsSlotRef}
          onBack={onBackFromDetails}
        />
      )}
      {isRewardsCardVerified ? (
        <RewardsCardDetails
          cardId={
            selectedWalletCard?.kind === 'wallet'
              ? selectedWalletCard.id
              : undefined
          }
          title={selectedCardTitle}
          visible={walletDetailsOpen}
          slotRef={selectedAutofillCard ? null : detailsSlotRef}
          onBack={onBackFromDetails}
        />
      ) : (
        <VerifyRewardsCard
          visible={walletDetailsOpen}
          slotRef={selectedAutofillCard ? null : detailsSlotRef}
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
