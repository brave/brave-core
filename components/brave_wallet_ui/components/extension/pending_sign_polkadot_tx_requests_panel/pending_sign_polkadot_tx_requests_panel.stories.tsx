// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'

// types
import { BraveWallet } from '../../../constants/types'

// mocks
import {
  mockPolkadotAccount,
  mockPolkadotMainnetNetwork,
  mockPolkadotSignRequestDetails,
  mockPolkadotSignRequestDetailsWithTip,
  mockSignPolkadotTransactionRequest,
  mockSignPolkadotTransactionRequestWithTip,
  mockUndescribablePolkadotSignRequestDetails,
  mockUndescribableSignPolkadotTransactionRequest,
} from '../../../common/constants/mocks'
import { mockNetworks } from '../../../stories/mock-data/mock-networks'

// components
import {
  WalletPanelStory, //
  WalletPanelStoryProps,
} from '../../../stories/wrappers/wallet-panel-story-wrapper'

import PendingSignPolkadotTransactionRequestsPanel from './pending_sign_polkadot_tx_requests_panel'

// The panel resolves the request's network and signing account through the
// API, neither of which the shared mocks carry by default.
const makeStoryProps = (
  requests: BraveWallet.SignPolkadotTransactionRequest[],
  details: Record<number, BraveWallet.PolkadotSignRequestDetails | null>,
): WalletPanelStoryProps => ({
  walletApiDataOverrides: {
    accountInfos: [mockPolkadotAccount],
    selectedAccountId: mockPolkadotAccount.accountId,
    networks: [...mockNetworks, mockPolkadotMainnetNetwork],
    signPolkadotTransactionRequests: requests,
    polkadotSignRequestDetails: details,
  },
  uiStateOverride: {},
})

export const _PendingSignPolkadotTransactionRequestsPanel = {
  name: 'Polkadot - Decoded Call',
  render: () => (
    <WalletPanelStory
      {...makeStoryProps([mockSignPolkadotTransactionRequest], {
        [mockSignPolkadotTransactionRequest.id]: mockPolkadotSignRequestDetails,
      })}
    >
      <PendingSignPolkadotTransactionRequestsPanel />
    </WalletPanelStory>
  ),
}

// A tip is rare, and gets its own row so it cannot read as a network fee.
export const _PendingSignPolkadotTransactionRequestsPanelWithTip = {
  name: 'Polkadot - Decoded Call With Tip',
  render: () => (
    <WalletPanelStory
      {...makeStoryProps([mockSignPolkadotTransactionRequestWithTip], {
        [mockSignPolkadotTransactionRequestWithTip.id]:
          mockPolkadotSignRequestDetailsWithTip,
      })}
    >
      <PendingSignPolkadotTransactionRequestsPanel />
    </WalletPanelStory>
  ),
}

// Nothing named the call, so the panel shows the warning and the raw payload
// with signing gated.
export const _PendingSignPolkadotTransactionRequestsPanelUndescribable = {
  name: 'Polkadot - Undescribable Call',
  render: () => (
    <WalletPanelStory
      {...makeStoryProps([mockUndescribableSignPolkadotTransactionRequest], {
        [mockUndescribableSignPolkadotTransactionRequest.id]:
          mockUndescribablePolkadotSignRequestDetails,
      })}
    >
      <PendingSignPolkadotTransactionRequestsPanel />
    </WalletPanelStory>
  ),
}

// Only the front of the queue is signable; the rest are reachable through the
// queue stepper in the top row.
export const _PendingSignPolkadotTransactionRequestsPanelQueue = {
  name: 'Polkadot - Queue',
  render: () => (
    <WalletPanelStory
      {...makeStoryProps(
        [
          mockSignPolkadotTransactionRequest,
          mockSignPolkadotTransactionRequestWithTip,
          mockUndescribableSignPolkadotTransactionRequest,
        ],
        {
          [mockSignPolkadotTransactionRequest.id]:
            mockPolkadotSignRequestDetails,
          [mockSignPolkadotTransactionRequestWithTip.id]:
            mockPolkadotSignRequestDetailsWithTip,
          [mockUndescribableSignPolkadotTransactionRequest.id]:
            mockUndescribablePolkadotSignRequestDetails,
        },
      )}
    >
      <PendingSignPolkadotTransactionRequestsPanel />
    </WalletPanelStory>
  ),
}

export default {
  parameters: {
    layout: 'centered',
  },
  title: 'Wallet/Panel/Panels/Sign Transaction',
  component: PendingSignPolkadotTransactionRequestsPanel,
}
