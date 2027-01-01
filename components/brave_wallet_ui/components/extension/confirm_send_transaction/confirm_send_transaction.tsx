// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Alert from '@brave/nala/react/alert'
import Icon from '@brave/nala/react/icon'

// Constants
import { BraveWallet } from '../../../constants/types'

// Queries
import {
  useGetDefaultFiatCurrencyQuery, //
} from '../../../common/slices/api.slice'

// Utils
import { getLocale } from '../../../../common/locale'
import Amount from '../../../utils/amount'
import {
  getTransactionMemo,
  getSetApprovalForAllOperator,
  isPolkadotAssetTransaction,
  isSetApprovalForAllTransaction,
} from '../../../utils/tx-utils'

// Hooks
import {
  usePendingTransactions, //
} from '../../../common/hooks/use-pending-transaction'

// Components
import {
  ConfirmationFooterActions, //
} from '../confirmation_footer_actions/confirmation_footer_actions'
import {
  ConfirmationNetworkFee, //
} from '../confirmation_network_fee/confirmation_network_fee'
import {
  ConfirmationTokenInfo, //
} from '../confirmation_token_info/confirmation_token_info'
import { ConfirmationHeader } from '../confirmation_header/confirmation_header'
import { LoadingPanel } from '../loading_panel/loading_panel'
import { BottomSheet } from '../../shared/bottom_sheet/bottom_sheet'
import {
  PendingTransactionDetails, //
} from '../pending_transaction_details/pending_transaction_details'
import {
  AdvancedTransactionSettings, //
} from '../advanced_transaction_settings/advanced_transaction_settings'
import { EditNetworkFee } from '../edit_network_fee/edit_network_fee'
import {
  CreateAccountIcon, //
} from '../../shared/create-account-icon/create-account-icon'
import {
  ConfirmRejectButtons, //
} from '../confirm_reject_buttons/confirm_reject_buttons'
import {
  ConfirmationError, //
} from '../confirmation_error/confirmation_error'
import {
  OriginInfoCard, //
} from '../origin_info_card/origin_info_card'
import {
  ApprovalForAllWarning, //
} from '../approval_for_all_warning/approval_for_all_warning'

// Styled Components
import {
  StyledWrapper,
  InfoBox,
  Card,
  Title,
  AlertWrapper,
} from './confirm_send_transaction.style'
import { Column, Row, VerticalDivider } from '../../shared/style'
import {
  ConfirmationInfoLabel,
  ConfirmationInfoText,
  ScrollableColumn,
} from '../shared-panel-styles'

export function ConfirmSendTransaction() {
  // State
  const [showEditNetworkFee, setShowEditNetworkFee] =
    React.useState<boolean>(false)
  const [showAdvancedTransactionSettings, setShowAdvancedTransactionSettings] =
    React.useState<boolean>(false)
  const [showTransactionDetails, setShowTransactionDetails] =
    React.useState<boolean>(false)
  const [showApprovalForAllWarning, setShowApprovalForAllWarning] =
    React.useState<boolean>(false)

  // Hooks
  const {
    transactionDetails,
    selectedPendingTransaction,
    queueNextTransaction,
    queuePreviousTransaction,
    transactionsQueueLength,
    rejectAllTransactions,
    onConfirm,
    onReject,
    transactionsNetwork,
    gasFee,
    updateUnapprovedTransactionNonce,
    fromAccount,
    fromAddress,
    toAccount,
    canEditNetworkFee,
    isEthereumTransaction,
    isAssociatedTokenAccountCreation,
    isConfirmButtonDisabled,
    isAccountSyncing,
    isShieldingFunds,
    isUnshieldingFunds,
    isMigratingFunds,
    insufficientFundsForGasError,
    insufficientFundsError,
  } = usePendingTransactions()

  // Queries
  const { data: defaultFiatCurrency } = useGetDefaultFiatCurrencyQuery()

  // Memos
  const totalAmount = React.useMemo(() => {
    if (
      !transactionDetails
      || !selectedPendingTransaction
      || !transactionsNetwork
    ) {
      return ''
    }
    if (
      selectedPendingTransaction.txType
        === BraveWallet.TransactionType.ERC20Transfer
      || selectedPendingTransaction.txType
        === BraveWallet.TransactionType.SolanaSPLTokenTransfer
      || selectedPendingTransaction.txType
        === BraveWallet.TransactionType
          .SolanaSPLTokenTransferWithAssociatedTokenAccountCreation
      || selectedPendingTransaction.txType
        === BraveWallet.TransactionType.CardanoSendToken
      || isPolkadotAssetTransaction(selectedPendingTransaction)
    ) {
      return (
        new Amount(transactionDetails.valueExact).formatAsAsset(
          undefined,
          transactionDetails.token?.symbol ?? '',
        )
        + ' + '
        + new Amount(gasFee)
          .divideByDecimals(transactionsNetwork.decimals)
          .formatAsAsset(6, transactionsNetwork.symbol)
      )
    }
    return new Amount(gasFee)
      .plus(transactionDetails.weiTransferredValue)
      .divideByDecimals(transactionsNetwork?.decimals ?? 18)
      .formatAsAsset(undefined, transactionsNetwork?.symbol ?? '')
  }, [
    selectedPendingTransaction,
    transactionDetails,
    transactionsNetwork,
    gasFee,
  ])

  const memoText = getTransactionMemo(selectedPendingTransaction)

  const isApprovalForAllTx =
    !!selectedPendingTransaction
    && isSetApprovalForAllTransaction(selectedPendingTransaction)

  // The operator (spender) being granted approval over the NFT collection.
  // effectiveRecipient is the NFT contract, so the "to" row has to use this.
  const approvalForAllOperator = selectedPendingTransaction
    ? getSetApprovalForAllOperator(selectedPendingTransaction)
    : ''

  // Methods
  const onConfirmOrMaybeShowWarning = React.useCallback(() => {
    if (isApprovalForAllTx) {
      setShowApprovalForAllWarning(true)
      return
    }
    onConfirm()
  }, [isApprovalForAllTx, onConfirm])

  const onConfirmAndCloseWarning = React.useCallback(() => {
    setShowApprovalForAllWarning(false)
    onConfirm()
  }, [onConfirm])

  if (!selectedPendingTransaction || !transactionDetails) {
    return <LoadingPanel />
  }

  return (
    <>
      <StyledWrapper
        width='100%'
        height='100%'
        justifyContent='space-between'
      >
        {/* Header */}
        <ConfirmationHeader
          title={
            isShieldingFunds
              ? getLocale(S.BRAVE_WALLET_CONFIRM_SHIELD)
              : isUnshieldingFunds
                ? getLocale(S.BRAVE_WALLET_CONFIRM_UNSHIELD)
                : isMigratingFunds
                  ? getLocale(S.BRAVE_WALLET_CONFIRM_MIGRATE)
                  : getLocale(S.BRAVE_WALLET_CONFIRM_SEND)
          }
          transactionsQueueLength={transactionsQueueLength}
          queueNextTransaction={queueNextTransaction}
          queuePreviousTransaction={queuePreviousTransaction}
          rejectAllTransactions={rejectAllTransactions}
          close={onReject}
        />
        <ScrollableColumn
          width='100%'
          height='100%'
          justifyContent='flex-start'
        >
          <Column
            width='100%'
            padding='0px 16px'
            gap='8px'
          >
            {!selectedPendingTransaction.dappOriginInfo ? (
              <>
                <CreateAccountIcon
                  size='extra-huge'
                  account={fromAccount}
                />
                <Title textColor='primary'>
                  {getLocale(S.BRAVE_WALLET_PANEL_TITLE)}
                </Title>
              </>
            ) : (
              <OriginInfoCard
                origin={selectedPendingTransaction.dappOriginInfo}
                orientation='vertical'
                noBackground={true}
              />
            )}
            <InfoBox width='100%'>
              {/* Approval for all warning */}
              {isApprovalForAllTx && (
                <AlertWrapper width='100%'>
                  <Alert type='error'>
                    <Icon
                      slot='icon'
                      name='warning-circle-filled'
                    />
                    <span slot='title'>
                      {getLocale(S.BRAVE_WALLET_APPROVAL_FOR_ALL_WARNING_TITLE)}
                    </span>
                    {getLocale(
                      S.BRAVE_WALLET_APPROVAL_FOR_ALL_WARNING_DESCRIPTION,
                    )}
                  </Alert>
                </AlertWrapper>
              )}

              {/* Swap details */}
              <Card
                width='100%'
                padding='16px'
                noTopRadius={isApprovalForAllTx}
              >
                {/* Send token and amount */}
                {!isApprovalForAllTx && (
                  <ConfirmationTokenInfo
                    token={transactionDetails.token}
                    label={
                      isShieldingFunds
                        ? 'shield'
                        : isUnshieldingFunds
                          ? 'unshield'
                          : isMigratingFunds
                            ? 'migrate'
                            : 'send'
                    }
                    valueExact={transactionDetails.valueExact}
                    fiatValue={transactionDetails.fiatValue}
                    network={transactionsNetwork}
                    account={fromAccount}
                    receiveAddress={fromAddress}
                  />
                )}

                {/* Divider */}
                {!isApprovalForAllTx && (
                  <Row
                    justifyContent='space-between'
                    padding='16px 0px'
                  >
                    <VerticalDivider />
                  </Row>
                )}

                {/* Recipient info. For setApprovalForAll, recipient is the
                    NFT contract; show the operator who receives access. */}
                <ConfirmationTokenInfo
                  label='to'
                  receiveAddress={
                    isApprovalForAllTx
                      ? approvalForAllOperator
                      : transactionDetails.recipient
                  }
                  isAssociatedTokenAccountCreation={
                    isAssociatedTokenAccountCreation
                  }
                  network={transactionsNetwork}
                  account={isApprovalForAllTx ? undefined : toAccount}
                />
              </Card>

              {/* Network fee details */}
              <Column
                width='100%'
                padding='16px'
                gap='8px'
              >
                <ConfirmationNetworkFee
                  transactionsNetwork={transactionsNetwork}
                  gasFee={gasFee}
                  transactionDetails={transactionDetails}
                  onClickEditNetworkFee={
                    canEditNetworkFee
                      ? () => setShowEditNetworkFee(true)
                      : undefined
                  }
                />
                <VerticalDivider />

                {/* Transaction total amount */}
                <Column width='100%'>
                  <Row justifyContent='space-between'>
                    <ConfirmationInfoLabel
                      textColor='secondary'
                      textAlign='left'
                    >
                      {getLocale(S.BRAVE_WALLET_CONFIRM_TRANSACTION_TOTAL)}
                    </ConfirmationInfoLabel>
                    <ConfirmationInfoLabel
                      textColor='primary'
                      textAlign='right'
                    >
                      {totalAmount}
                    </ConfirmationInfoLabel>
                  </Row>
                  <Row justifyContent='space-between'>
                    <ConfirmationInfoText
                      textColor='tertiary'
                      textAlign='left'
                    >
                      {getLocale(S.BRAVE_WALLET_CONFIRM_TRANSACTION_AMOUNT_FEE)}
                    </ConfirmationInfoText>
                    <ConfirmationInfoText
                      textColor='tertiary'
                      textAlign='right'
                    >
                      {new Amount(transactionDetails.fiatValue)
                        .plus(transactionDetails.gasFeeFiat)
                        .formatAsFiat(defaultFiatCurrency)}
                    </ConfirmationInfoText>
                  </Row>
                </Column>

                {/* Transaction Memo */}
                {memoText && (
                  <>
                    <VerticalDivider />
                    <Column width='100%'>
                      <Row justifyContent='flex-start'>
                        <ConfirmationInfoLabel
                          textColor='secondary'
                          textAlign='left'
                        >
                          {getLocale(S.BRAVE_WALLET_MEMO)}
                        </ConfirmationInfoLabel>
                      </Row>
                      <Row justifyContent='flex-start'>
                        <ConfirmationInfoText
                          textColor='tertiary'
                          textAlign='left'
                        >
                          {memoText}
                        </ConfirmationInfoText>
                      </Row>
                    </Column>
                  </>
                )}
              </Column>

              {/* Transaction errors */}
              <ConfirmationError
                insufficientFundsError={insufficientFundsError}
                insufficientFundsForGasError={insufficientFundsForGasError}
                transactionDetails={transactionDetails}
                transactionsNetwork={transactionsNetwork}
                account={fromAccount}
              />
            </InfoBox>

            {/* Advanced settings and details buttons */}
            <ConfirmationFooterActions
              onClickAdvancedSettings={
                isEthereumTransaction
                  ? () => setShowAdvancedTransactionSettings(true)
                  : undefined
              }
              onClickDetails={() => {
                setShowTransactionDetails(true)
              }}
            />
          </Column>
        </ScrollableColumn>

        {/* Confirm and reject buttons */}
        <ConfirmRejectButtons
          onConfirm={onConfirmOrMaybeShowWarning}
          onReject={onReject}
          isConfirmButtonDisabled={isConfirmButtonDisabled}
          confirmationId={selectedPendingTransaction.id}
          isAccountSyncing={isAccountSyncing}
          isShieldingFunds={isShieldingFunds}
          isUnshieldingFunds={isUnshieldingFunds}
          isMigratingFunds={isMigratingFunds}
        />
      </StyledWrapper>

      {/* Transaction details */}
      <BottomSheet
        isOpen={showTransactionDetails}
        title={getLocale(S.BRAVE_WALLET_DETAILS)}
        onClose={() => setShowTransactionDetails(false)}
      >
        <PendingTransactionDetails
          transactionInfo={selectedPendingTransaction}
          instructions={transactionDetails.instructions}
        />
      </BottomSheet>

      {/* Advanced transaction settings */}
      <BottomSheet
        isOpen={showAdvancedTransactionSettings}
        title={getLocale(S.BRAVE_WALLET_ADVANCED_TRANSACTION_SETTINGS)}
        onClose={() => setShowAdvancedTransactionSettings(false)}
      >
        <AdvancedTransactionSettings
          onCancel={() => setShowAdvancedTransactionSettings(false)}
          nonce={transactionDetails.nonce}
          onSave={(nonce: string) =>
            updateUnapprovedTransactionNonce({
              chainId: selectedPendingTransaction.chainId,
              txMetaId: selectedPendingTransaction.id,
              nonce: nonce,
            })
          }
        />
      </BottomSheet>

      {/* Edit network fee */}
      <EditNetworkFee
        isOpen={showEditNetworkFee}
        onCancel={() => setShowEditNetworkFee(false)}
      />

      {/* Approval for all warning */}
      {isApprovalForAllTx && showApprovalForAllWarning && (
        <ApprovalForAllWarning
          onConfirm={onConfirmAndCloseWarning}
          onReject={onReject}
          address={approvalForAllOperator}
        />
      )}
    </>
  )
}
