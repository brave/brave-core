// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import { assertNotReached } from 'chrome://resources/js/assert.js'

// types
import { BraveWallet, SerializableSolanaTxData } from '../constants/types'

export const emptyNetwork: BraveWallet.NetworkInfo = {
  chainId: '',
  chainName: '',
  activeRpcEndpointIndex: 0,
  rpcEndpoints: [],
  blockExplorerUrls: [],
  iconUrls: [],
  symbol: '',
  symbolName: '',
  decimals: 0,
  coin: BraveWallet.CoinType.ETH,
  supportedKeyrings: [],
}

export const getNetworkInfo = (
  chainId: string,
  coin: BraveWallet.CoinType,
  list: BraveWallet.NetworkInfo[],
) => {
  for (let it of list) {
    if (it.chainId === chainId && it.coin === coin) {
      return it
    }
  }
  return emptyNetwork
}

export const networkSupportsAccount = (
  network: Pick<BraveWallet.NetworkInfo, 'coin' | 'supportedKeyrings'>,
  accountId: BraveWallet.AccountId,
) => {
  return (
    network.coin === accountId.coin
    && network.supportedKeyrings.includes(accountId.keyringId)
  )
}

const ENS_EVM_COIN_TYPE_BASE = 0x80000000n

/**
 * Whether ENS names can be resolved for sends on `network`. Matches the
 * networks JsonRpcService.EnsGetAddr supports: EVM chains with a valid
 * ENSIP-11 31-bit chain ID, and the mainnet of each other coin, because ENS
 * records hold mainnet addresses.
 */
export const isEnsSupportedNetwork = (
  network: Pick<BraveWallet.NetworkInfo, 'coin' | 'chainId'>,
) => {
  switch (network.coin) {
    case BraveWallet.CoinType.ETH: {
      if (!/^0x[0-9a-f]+$/i.test(network.chainId)) {
        return false
      }
      const id = BigInt(network.chainId)
      return id > 0n && id < ENS_EVM_COIN_TYPE_BASE
    }
    case BraveWallet.CoinType.SOL:
      return network.chainId === BraveWallet.SOLANA_MAINNET
    case BraveWallet.CoinType.FIL:
      return network.chainId === BraveWallet.FILECOIN_MAINNET
    case BraveWallet.CoinType.BTC:
      return network.chainId === BraveWallet.BITCOIN_MAINNET
    case BraveWallet.CoinType.ZEC:
      return network.chainId === BraveWallet.Z_CASH_MAINNET
    case BraveWallet.CoinType.ADA:
      return network.chainId === BraveWallet.CARDANO_MAINNET
    case BraveWallet.CoinType.DOT:
      return (
        network.chainId === BraveWallet.POLKADOT_MAINNET
        || network.chainId === BraveWallet.POLKADOT_MAINNET_ASSET_HUB
      )
    default:
      return false
  }
}

export const filterNetworksForAccount = (
  networks: BraveWallet.NetworkInfo[],
  accountId: BraveWallet.AccountId,
): BraveWallet.NetworkInfo[] => {
  if (!networks) {
    return []
  }
  return networks.filter((network) =>
    networkSupportsAccount(network, accountId),
  )
}

export const getTokensNetwork = (
  networks: BraveWallet.NetworkInfo[],
  token: BraveWallet.BlockchainToken,
): BraveWallet.NetworkInfo => {
  if (!networks) {
    return emptyNetwork
  }

  const network = networks.filter((n) => n.chainId === token.chainId)
  if (network.length > 1) {
    return (
      network?.find(
        (n) => n.symbol.toLowerCase() === token.symbol.toLowerCase(),
      ) ?? emptyNetwork
    )
  }

  return network[0] ?? emptyNetwork
}

export type TxDataPresence = {
  ethTxData?: Partial<BraveWallet.TxDataUnion['ethTxData']> | undefined
  ethTxData1559?: Partial<BraveWallet.TxDataUnion['ethTxData1559']> | undefined
  solanaTxData?:
    | Partial<BraveWallet.TxDataUnion['solanaTxData']>
    | SerializableSolanaTxData
    | undefined
  filTxData?: Partial<BraveWallet.TxDataUnion['filTxData']> | undefined
  btcTxData?: Partial<BraveWallet.TxDataUnion['btcTxData']> | undefined
  zecTxData?: Partial<BraveWallet.TxDataUnion['zecTxData']> | undefined
  cardanoTxData?: Partial<BraveWallet.TxDataUnion['cardanoTxData']> | undefined
  polkadotTxData?:
    | Partial<BraveWallet.TxDataUnion['polkadotTxData']>
    | undefined
}

export const getCoinFromTxDataUnion = <T extends TxDataPresence>(
  txDataUnion: T,
): BraveWallet.CoinType => {
  if (txDataUnion.ethTxData || txDataUnion.ethTxData1559) {
    return BraveWallet.CoinType.ETH
  }
  if (txDataUnion.filTxData) {
    return BraveWallet.CoinType.FIL
  }
  if (txDataUnion.solanaTxData) {
    return BraveWallet.CoinType.SOL
  }
  if (txDataUnion.btcTxData) {
    return BraveWallet.CoinType.BTC
  }
  if (txDataUnion.zecTxData) {
    return BraveWallet.CoinType.ZEC
  }
  if (txDataUnion.cardanoTxData) {
    return BraveWallet.CoinType.ADA
  }
  if (txDataUnion.polkadotTxData) {
    return BraveWallet.CoinType.DOT
  }

  assertNotReached('Unknown transaction coin')
}

export const reduceNetworkDisplayName = (name?: string) => {
  if (!name) {
    return ''
  }
  return name.split(' ')[0]
}
