// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'

// Types
import { WalletCardIds } from '$wallet/constants/types'

// Utils
import { getLocale } from '$web-common/locale'

// Queries and mutations
import {
  useFreezeRewardsCardMutation,
  useGetIsRewardsCardFrozenQuery,
  useUnfreezeRewardsCardMutation,
} from '$wallet/common/slices/api.slice'

// Options
import { WalletCardOptions } from '$wallet/options/wallet-card-options'

// Styles
import { Dialog } from './freeze_unfreeze_card_popup.style'
import { Row } from '$wallet/components/shared/style'
import { Button } from '$wallet/card_hub/card_hub.style'

interface Props {
  cardId: WalletCardIds
  isOpen: boolean
  onClose: () => void
}

export const FreezeUnfreezeCardPopup = (props: Props) => {
  const { cardId, isOpen, onClose } = props

  // Queries and mutations
  const { data: isFrozen = false } = useGetIsRewardsCardFrozenQuery(cardId)
  const [freezeRewardsCard] = useFreezeRewardsCardMutation()
  const [unfreezeRewardsCard] = useUnfreezeRewardsCardMutation()

  // Computed
  const cardLabelKey = WalletCardOptions.find(
    (option) => option.id === cardId,
  )?.label
  const cardName = cardLabelKey ? getLocale(cardLabelKey) : ''

  // Methods
  const onFreezeOrUnfreezeCard = () => {
    const updateFrozenState = isFrozen ? unfreezeRewardsCard : freezeRewardsCard
    void updateFrozenState(cardId).then(() => onClose())
  }

  return (
    <Dialog
      onClose={onClose}
      isOpen={isOpen}
    >
      <div slot='subtitle'>
        {getLocale(
          isFrozen
            ? S.BRAVE_WALLET_UNFREEZE_CARD_TITLE
            : S.BRAVE_WALLET_FREEZE_CARD_TITLE,
        ).replace('$1', cardName)}
      </div>
      <div>
        {getLocale(
          isFrozen
            ? S.BRAVE_WALLET_UNFREEZE_CARD_DESCRIPTION
            : S.BRAVE_WALLET_FREEZE_CARD_DESCRIPTION,
        )}
      </div>
      <Row
        slot='actions'
        gap='8px'
      >
        <Button
          onClick={onClose}
          kind='outline'
        >
          {getLocale(S.BRAVE_WALLET_BUTTON_CANCEL)}
        </Button>
        <Button onClick={onFreezeOrUnfreezeCard}>
          {getLocale(
            isFrozen
              ? S.BRAVE_WALLET_UNFREEZE_CARD_BUTTON
              : S.BRAVE_WALLET_FREEZE_CARD_BUTTON,
          )}
        </Button>
      </Row>
    </Dialog>
  )
}
