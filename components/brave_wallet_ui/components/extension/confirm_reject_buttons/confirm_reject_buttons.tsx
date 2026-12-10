// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Button from '@brave/nala/react/button'

// Hooks
import { useDisabledDelay } from '../../../common/hooks/use_disabled_delay'
import { useUnsafeUISelector } from '../../../common/hooks/use-safe-selector'
import { UISelectors } from '../../../common/selectors'

// Utils
import { getLocale } from '../../../../common/locale'

// Styled Components
import { Row } from '../../shared/style'

export interface Props {
  onConfirm: (() => Promise<void>) | (() => void)
  onReject: () => void
  isConfirmButtonDisabled: boolean
  // Restarts the confirm delay when a new request is shown in this panel.
  confirmationId?: string
  isAccountSyncing?: boolean
  isShieldingFunds?: boolean
  isUnshieldingFunds?: boolean
  isMigratingFunds?: boolean
}

export const ConfirmRejectButtons = (props: Props) => {
  const {
    onConfirm,
    onReject,
    isConfirmButtonDisabled,
    confirmationId,
    isAccountSyncing,
    isShieldingFunds,
    isUnshieldingFunds,
    isMigratingFunds,
  } = props

  // selectors
  const submittingTransaction = useUnsafeUISelector(
    UISelectors.submittingTransaction,
  )
  const isConfirmDelayed = useDisabledDelay(confirmationId)

  // State
  const [transactionConfirmed, setTranactionConfirmed] = React.useState(false)

  // Methods
  const onClickConfirmTransaction = React.useCallback(async () => {
    if (isConfirmDelayed) {
      return
    }
    // Sets transactionConfirmed state to disable the send button to prevent
    // being clicked again and submitting the same transaction.
    setTranactionConfirmed(true)
    await onConfirm()
  }, [isConfirmDelayed, onConfirm])

  const isTransactionConfirmedOrSubmitting =
    transactionConfirmed || !!submittingTransaction
  const isConfirmButtonDisabledOrSubmitting =
    isConfirmButtonDisabled || !!submittingTransaction || isConfirmDelayed

  return (
    <Row
      padding='16px'
      gap='8px'
    >
      <Button
        kind='outline'
        size='medium'
        onClick={onReject}
        disabled={isTransactionConfirmedOrSubmitting}
        isDisabled={isTransactionConfirmedOrSubmitting}
      >
        {getLocale(S.BRAVE_WALLET_ALLOW_SPEND_REJECT_BUTTON)}
      </Button>
      <Button
        kind='filled'
        size='medium'
        onClick={onClickConfirmTransaction}
        disabled={isConfirmButtonDisabledOrSubmitting}
        isDisabled={isConfirmButtonDisabledOrSubmitting}
        isLoading={isTransactionConfirmedOrSubmitting}
      >
        {isAccountSyncing
          ? getLocale(S.BRAVE_WALLET_SYNCING)
          : isShieldingFunds
            ? getLocale(S.BRAVE_WALLET_SHIELD_ZEC)
            : isUnshieldingFunds
              ? getLocale(S.BRAVE_WALLET_UNSHIELD_ZEC)
              : isMigratingFunds
                ? getLocale(S.BRAVE_WALLET_MIGRATE_ZEC)
                : getLocale(S.BRAVE_WALLET_ALLOW_SPEND_CONFIRM_BUTTON)}
      </Button>
    </Row>
  )
}
