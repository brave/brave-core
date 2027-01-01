// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'

// types
import { BraveWallet } from '$wallet/constants/types'

// hooks
import {
  useGetPendingSignPolkadotTransactionRequestsQuery,
  useProcessSignPolkadotTransactionRequestMutation,
} from '$wallet/common/slices/api.slice'
import { useAccountQuery } from '$wallet/common/slices/api.slice.extra'

export interface UseProcessPolkadotTxProps {
  request: BraveWallet.SignPolkadotTransactionRequest
}

export const useProcessSignPolkadotTransaction = (
  props: UseProcessPolkadotTxProps,
) => {
  // mutations
  const [processSignPolkadotTransactionRequest] =
    useProcessSignPolkadotTransactionRequestMutation()

  // methods
  const cancelSign = React.useCallback(async () => {
    await processSignPolkadotTransactionRequest({
      approved: false,
      id: props.request.id,
      error: null,
    }).unwrap()
  }, [props.request.id, processSignPolkadotTransactionRequest])

  const sign = React.useCallback(async () => {
    await processSignPolkadotTransactionRequest({
      approved: true,
      id: props.request.id,
      error: null,
    }).unwrap()
  }, [props.request.id, processSignPolkadotTransactionRequest])

  // render
  return {
    cancelSign,
    sign,
  }
}

export const useSignPolkadotTransactionsQueue = () => {
  // state
  const [requestedQueueNumber, setQueueNumber] = React.useState<number>(1)

  // queries
  const { data: signPolkadotTransactionRequests } =
    useGetPendingSignPolkadotTransactionRequestsQuery()

  // computed
  // The queue length can shrink out from underneath us if a user signs a
  // request and then immediately clicks Next. This means that the queue number
  // would wind up becoming out of bounds when the length of the queue itself
  // shrinks.
  const queueLength = signPolkadotTransactionRequests?.length || 0
  const queueNumber = Math.min(requestedQueueNumber, Math.max(queueLength, 1))
  const queueIndex = queueNumber - 1

  const selectedRequest = signPolkadotTransactionRequests
    ? signPolkadotTransactionRequests.at(queueIndex)
    : undefined
  const { account } = useAccountQuery(selectedRequest?.accountId)

  // force signing messages in-order
  const isDisabled = queueNumber !== 1

  // methods
  const queueNextSignTransaction = React.useCallback(() => {
    setQueueNumber(queueNumber === queueLength ? 1 : queueNumber + 1)
  }, [queueLength, queueNumber])

  // render
  return {
    selectedRequest,
    isDisabled,
    signingAccount: account,
    queueNextSignTransaction,
    queueLength,
    queueNumber,
    queueIndex,
  }
}
