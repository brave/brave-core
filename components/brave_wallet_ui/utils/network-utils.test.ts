// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.
import {
  getNetworkInfo,
  emptyNetwork,
  filterNetworksForAccount,
  getTokensNetwork,
  getCoinFromTxDataUnion,
  networkSupportsAccount,
  isEnsSupportedNetwork,
} from './network-utils'
import {
  mockBitcoinMainnet,
  mockBitcoinTestnet,
  mockEthMainnet,
  mockNetworks,
} from '../stories/mock-data/mock-networks'
import { BraveWallet } from '../constants/types'
import { mockNewAssetOptions } from '../stories/mock-data/mock-asset-options'
import {
  mockBitcoinAccount,
  mockEthAccount,
} from '../stories/mock-data/mock-wallet-accounts'

const ethToken = mockNewAssetOptions[0]
const bnbToken = mockNewAssetOptions[2]
const ethMainNetwork = mockNetworks[0]

describe('getNetworkInfo', () => {
  it('should return network info', () => {
    const { chainId, coin } = ethMainNetwork
    expect(getNetworkInfo(chainId, coin, mockNetworks)).toEqual(ethMainNetwork)
  })

  it('should return network object with default values if network with chainId is not found', () => {
    const chainId = 'fakeChainId'
    const coin = BraveWallet.CoinType.ETH
    expect(getNetworkInfo(chainId, coin, mockNetworks)).toEqual(emptyNetwork)
  })
})

describe('networkSupportsAccount', () => {
  it('ETH mainnet should match ETH account', () => {
    expect(
      networkSupportsAccount(mockEthMainnet, mockEthAccount.accountId),
    ).toBeTruthy()
  })
  it('ETH mainnet should not match BTC account', () => {
    expect(
      networkSupportsAccount(mockEthMainnet, mockBitcoinAccount.accountId),
    ).toBeFalsy()
  })
  it('BTC mainnet should match Bitcoin mainnet account', () => {
    expect(
      networkSupportsAccount(mockBitcoinMainnet, mockBitcoinAccount.accountId),
    ).toBeTruthy()
  })
  it('BTC testnet should not match Bitcoin mainnet account', () => {
    expect(
      networkSupportsAccount(mockBitcoinTestnet, mockBitcoinAccount.accountId),
    ).toBeFalsy()
  })
})

describe('filterNetworksForAccount', () => {
  it('CoinType ETH, should return all ETH networks', () => {
    expect(
      filterNetworksForAccount(mockNetworks, mockEthAccount.accountId),
    ).toEqual(mockNetworks.filter((n) => n.coin === BraveWallet.CoinType.ETH))
  })
  it('CoinType BTC, should return Bitcoin mainnet', () => {
    expect(
      filterNetworksForAccount(mockNetworks, mockBitcoinAccount.accountId),
    ).toEqual([mockBitcoinMainnet])
  })
})

describe('getTokensNetwork', () => {
  it('Ethereum with chainId 0x1, should return ETH Mainnet info', () => {
    expect(getTokensNetwork(mockNetworks, ethToken)).toEqual(ethMainNetwork)
  })
  it('Binance Coin with chainId 0xaa36a7, should return ETH Sepolia Testnetwork info', () => {
    expect(getTokensNetwork(mockNetworks, bnbToken)).toEqual(mockNetworks[1])
  })
})

describe('getCoinFromTxDataUnion', () => {
  it('Filecoin transaction', () => {
    expect(
      getCoinFromTxDataUnion({
        filTxData: {} as BraveWallet.FilTxData,
        ethTxData: undefined,
        ethTxData1559: undefined,
        solanaTxData: undefined,
        btcTxData: undefined,
      }),
    ).toEqual(BraveWallet.CoinType.FIL)
  })
  it('Ethereum transaction', () => {
    expect(
      getCoinFromTxDataUnion({
        filTxData: undefined,
        ethTxData: {} as BraveWallet.TxData,
        ethTxData1559: undefined,
        solanaTxData: undefined,
        btcTxData: undefined,
      }),
    ).toEqual(BraveWallet.CoinType.ETH)
  })
  it('Ethereum1559 transaction', () => {
    expect(
      getCoinFromTxDataUnion({
        filTxData: undefined,
        ethTxData: undefined,
        ethTxData1559: {} as BraveWallet.TxData1559,
        solanaTxData: undefined,
        btcTxData: undefined,
      }),
    ).toEqual(BraveWallet.CoinType.ETH)
  })
  it('Solana transaction', () => {
    expect(
      getCoinFromTxDataUnion({
        filTxData: undefined,
        ethTxData: undefined,
        ethTxData1559: undefined,
        solanaTxData: {} as BraveWallet.SolanaTxData,
        btcTxData: undefined,
      }),
    ).toEqual(BraveWallet.CoinType.SOL)
  })
  it('Bitcoin transaction', () => {
    expect(
      getCoinFromTxDataUnion({
        filTxData: undefined,
        ethTxData: undefined,
        ethTxData1559: undefined,
        solanaTxData: undefined,
        btcTxData: {} as BraveWallet.BtcTxData,
      }),
    ).toEqual(BraveWallet.CoinType.BTC)
  })
})

describe('isEnsSupportedNetwork', () => {
  it('supports EVM chains with ENSIP-11 representable chain IDs', () => {
    for (const chainId of [
      BraveWallet.MAINNET_CHAIN_ID,
      BraveWallet.BASE_MAINNET_CHAIN_ID,
      BraveWallet.SEPOLIA_CHAIN_ID,
      '0x7fffffff',
    ]) {
      expect(
        isEnsSupportedNetwork({ coin: BraveWallet.CoinType.ETH, chainId }),
      ).toBe(true)
    }
  })

  it('rejects EVM chains outside ENSIP-11 31-bit bounds or malformed', () => {
    for (const chainId of [
      BraveWallet.PALM_CHAIN_ID,
      '0x80000000',
      '0x0',
      '',
      '2105',
      '0xzz',
    ]) {
      expect(
        isEnsSupportedNetwork({ coin: BraveWallet.CoinType.ETH, chainId }),
      ).toBe(false)
    }
  })

  it('supports other coins on mainnet only', () => {
    const cases: Array<[BraveWallet.CoinType, string, boolean]> = [
      [BraveWallet.CoinType.SOL, BraveWallet.SOLANA_MAINNET, true],
      [BraveWallet.CoinType.SOL, BraveWallet.SOLANA_TESTNET, false],
      [BraveWallet.CoinType.BTC, BraveWallet.BITCOIN_MAINNET, true],
      [BraveWallet.CoinType.BTC, BraveWallet.BITCOIN_TESTNET, false],
      [BraveWallet.CoinType.ZEC, BraveWallet.Z_CASH_MAINNET, true],
      [BraveWallet.CoinType.ZEC, BraveWallet.Z_CASH_TESTNET, false],
      [BraveWallet.CoinType.ADA, BraveWallet.CARDANO_MAINNET, true],
      [BraveWallet.CoinType.ADA, BraveWallet.CARDANO_TESTNET, false],
      [BraveWallet.CoinType.FIL, BraveWallet.FILECOIN_MAINNET, true],
      [BraveWallet.CoinType.FIL, BraveWallet.FILECOIN_TESTNET, false],
      [BraveWallet.CoinType.DOT, BraveWallet.POLKADOT_MAINNET, true],
      [BraveWallet.CoinType.DOT, BraveWallet.POLKADOT_MAINNET_ASSET_HUB, true],
      [BraveWallet.CoinType.DOT, BraveWallet.POLKADOT_TESTNET, false],
    ]
    for (const [coin, chainId, supported] of cases) {
      expect(isEnsSupportedNetwork({ coin, chainId })).toBe(supported)
    }
  })
})
