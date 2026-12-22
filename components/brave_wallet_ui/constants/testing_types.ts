// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { NativeAssetBalanceRegistry } from '../common/constants/mocks'
import { TokenBalancesRegistry } from '../common/slices/entities/token-balance.entity'
import { BraveWallet, RewardsExternalWallet } from './types'

export interface WalletApiDataOverrides {
  isWalletCreated?: boolean
  selectedCoin?: BraveWallet.CoinType
  selectedAccountId?: BraveWallet.AccountId
  chainIdsForCoins?: Record<BraveWallet.CoinType, string>
  networks?: BraveWallet.NetworkInfo[]
  defaultBaseCurrency?: string
  transactionInfos?: BraveWallet.TransactionInfo[]
  blockchainTokens?: BraveWallet.BlockchainToken[]
  userAssets?: BraveWallet.BlockchainToken[]
  accountInfos?: BraveWallet.AccountInfo[]
  nativeBalanceRegistry?: NativeAssetBalanceRegistry
  tokenBalanceRegistry?: TokenBalancesRegistry
  signSolTransactionsRequests?: BraveWallet.SignSolTransactionsRequest[]
  signCardanoTransactionRequests?: BraveWallet.SignCardanoTransactionRequest[]
  signMessageRequests?: BraveWallet.SignMessageRequest[]
  signPolkadotTransactionRequests?: BraveWallet.SignPolkadotTransactionRequest[]
  polkadotSignRequestDetails?: Record<
    number,
    BraveWallet.PolkadotSignRequestDetails | null
  >
}

export type BraveRewardsProxyOverrides = Partial<{
  rewardsEnabled: boolean
  balance: number
  externalWallet: RewardsExternalWallet | null
  isRewardsCardVerified: boolean
}>
