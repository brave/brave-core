// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { skipToken } from '@reduxjs/toolkit/query/react'

// Hooks
import {
  useSignPolkadotTransactionsQueue, //
} from '$wallet/common/hooks/use_sign_polkadot_tx_queue'
import {
  useGetNetworkQuery,
  useGetPolkadotSignRequestDetailsQuery,
  useProcessSignPolkadotTransactionRequestMutation,
} from '$wallet/common/slices/api.slice'

// Components
import SignPolkadotTxPanel from '$wallet/components/extension/sign-panel/sign_polkadot_tx_panel'
import { LoadingPanel } from '$wallet/components/extension/loading_panel/loading_panel'

// Style
import { LongWrapper } from '$wallet/stories/style'

export const PendingSignPolkadotTransactionRequestsPanel: React.FC = () => {
  // custom hooks
  const {
    isDisabled,
    queueLength,
    queueNextSignTransaction,
    queueNumber,
    selectedRequest,
    signingAccount,
  } = useSignPolkadotTransactionsQueue()

  const { data: network } = useGetNetworkQuery(
    selectedRequest ? selectedRequest.chainId : skipToken,
  )

  // The description and fee are fetched here rather than gating the whole panel
  // on them, so the risk step stays interactive while the decode is in flight.
  const {
    currentData: details,
    isFetching: isFetchingDetails,
    isSuccess: isDetailsSuccess,
  } = useGetPolkadotSignRequestDetailsQuery(
    selectedRequest ? selectedRequest.id : skipToken,
  )

  // mutations
  const [processSignPolkadotTransactionRequest] =
    useProcessSignPolkadotTransactionRequestMutation()

  // computed
  // If the PanelHandler Remote has been its peer disconnected, as is the case
  // for tests, don't assume the signing request is undescribable.
  const isUndescribable = !isFetchingDetails && isDetailsSuccess && !details

  // effects
  // The Sign button can never ungate for a request nothing described, so reject
  // it rather than leaving the panel parked on it with the dapp still waiting.
  // Only the front of the queue can be processed, hence the isDisabled check: a
  // failure further back is rejected once it reaches the front.
  React.useEffect(() => {
    if (!selectedRequest || isDisabled || !isUndescribable) {
      return
    }

    processSignPolkadotTransactionRequest({
      approved: false,
      id: selectedRequest.id,
      error: 'failed to decode the signing request',
    })
  }, [
    isDisabled,
    isUndescribable,
    processSignPolkadotTransactionRequest,
    selectedRequest,
  ])

  // Loading
  if (
    !network
    || !selectedRequest
    || !signingAccount
    // Our useEffect() hook automatically rejects undescribable requests. Only
    // show the loading panel when we have such a request and we're on the first
    // panel in the queue.
    || (isUndescribable && !isDisabled)
  ) {
    return <LoadingPanel />
  }

  return (
    <LongWrapper padding='0px'>
      <SignPolkadotTxPanel
        details={details ?? null}
        isFetchingDetails={isFetchingDetails}
        isSigningDisabled={isDisabled}
        network={network}
        queueLength={queueLength}
        queueNextSignTransaction={queueNextSignTransaction}
        queueNumber={queueNumber}
        selectedRequest={selectedRequest}
        signingAccount={signingAccount}
      />
    </LongWrapper>
  )
}

export default PendingSignPolkadotTransactionRequestsPanel
