// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// utils
import {
  buildExplorerUrl,
  openBlockExplorerURL,
  openCrossSiteUrl,
} from './block-explorer-utils'

// mocks
import {
  mockNetwork,
  mockFilecoinMainnetNetwork,
  mockFilecoinTestnetNetwork,
  mockSolanaTestnetNetwork,
  mockSolanaMainnetNetwork,
  mockBtcMainnetNetwork,
  mockZecMainnetNetwork,
  mockZecTestnetNetwork,
  mockPolkadotMainnetNetwork,
} from '$wallet/common/constants/mocks'

import getAPIProxy, { resetAPIProxy } from '../common/async/bridge'

const mockPageOpenExplorer = jest.fn()
const mockPanelOpenExplorer = jest.fn()

// Jest maps ../common/async/bridge to the shared mock, which has neither
// WebUI handler.
function useExplorerHandler(which: 'page' | 'panel') {
  const proxy = getAPIProxy() as {
    pageHandler?: { openCrossSiteUrl: jest.Mock }
    panelHandler?: { openCrossSiteUrl: jest.Mock }
  }
  if (which === 'panel') {
    proxy.panelHandler = { openCrossSiteUrl: mockPanelOpenExplorer }
    delete proxy.pageHandler
    return
  }
  proxy.pageHandler = { openCrossSiteUrl: mockPageOpenExplorer }
  delete proxy.panelHandler
}

const ethereumTransactionId =
  '0xc0b00b52d0e4ea19d81f51730adc79a1850ce4c08c38e630b0c6668760d264c0'
const fileCointTransactionId =
  'bafy2bzacec7altnqomkd6mu2kqrfgfontjfsg67xjv6zs3vn3wakumhj3bttg'
const solanaTransacitonId =
  'wi14VnU8msHsmNq4N9j7YAWu7jdDPUxMKKM2VLcstSevKv4NfKbxNEUtMquSoMjtZUMd4YSASzmwvDamkWTfh9b'
const bitcoinTransactionId =
  '7b4c1acbb7e6510ee9473db0ecf8bf4a99eb246dad0b9aa1be4a991e0bd36fc2'
const bitcoinAddress = 'bc1qlcqtaqx8qnacsgv4z3uv0dhlvrl066lh8secet'
const zcashTransactionId =
  '3bc513afc84befb9774f667eb4e63266a7229ab1fdb43476dd7c3a33d16b3101'
const zcashAddress = 't1UYsZVJkLPeMjxEtACvSxfWuNmddpWaqK7'
const polkadotAddress = '15oF4uVJwmo4TdGW7VfQxNLavjCXviqxT9S1MgbjMNHr6Sp5'
const polkadotExtrinsicId =
  '0x5f9f8e3b0a7c6d5e4f3a2b1c0d9e8f7a6b5c4d3e2f1a0b9c8d7e6f5a4b3c2d1e'

it('ethereum explorer url', () => {
  const assertion = buildExplorerUrl(
    mockNetwork,
    'tx',
    ethereumTransactionId,
    undefined,
  )
  expect(assertion).toEqual(`https://etherscan.io/tx/${ethereumTransactionId}`)
})

it('filecoin mainnet explorer url', () => {
  const assertion = buildExplorerUrl(
    mockFilecoinMainnetNetwork,
    'tx',
    fileCointTransactionId,
    undefined,
  )
  expect(assertion).toEqual(
    `https://filscan.io/tipset/message-detail?cid=${fileCointTransactionId}`,
  )
})

it('filecoin test explorer url', () => {
  const assertion = buildExplorerUrl(
    mockFilecoinTestnetNetwork,
    'tx',
    fileCointTransactionId,
    undefined,
  )
  expect(assertion).toEqual(
    `https://calibration.filscan.io/tipset/message-detail?cid=${fileCointTransactionId}`,
  )
})

it('solana test explorer url', () => {
  const assertion = buildExplorerUrl(
    mockSolanaTestnetNetwork,
    'tx',
    solanaTransacitonId,
    undefined,
  )
  expect(assertion).toEqual(
    `https://explorer.solana.com/tx/${solanaTransacitonId}?cluster=testnet`,
  )
})

it('solana mainnet explorer url', () => {
  const assertion = buildExplorerUrl(
    mockSolanaMainnetNetwork,
    'tx',
    solanaTransacitonId,
    undefined,
  )
  expect(assertion).toEqual(
    `https://explorer.solana.com/tx/${solanaTransacitonId}`,
  )
})

it('btc mainnet explorer url for tx', () => {
  const assertion = buildExplorerUrl(
    mockBtcMainnetNetwork,
    'tx',
    bitcoinTransactionId,
    undefined,
  )
  expect(assertion).toEqual(
    `https://www.blockchain.com/explorer/transactions/btc/${bitcoinTransactionId}`,
  )
})

it('btc mainnet explorer url for address', () => {
  const assertion = buildExplorerUrl(
    mockBtcMainnetNetwork,
    'address',
    bitcoinAddress,
    undefined,
  )
  expect(assertion).toEqual(
    `https://www.blockchain.com/explorer/addresses/btc/${bitcoinAddress}`,
  )
})

it('btc mainnet explorer url for unsupported type', () => {
  const assertion = buildExplorerUrl(
    mockBtcMainnetNetwork,
    'token',
    bitcoinAddress,
    undefined,
  )
  expect(assertion).toEqual(
    `https://www.blockchain.com/explorer/search?search=${bitcoinAddress}`,
  )
})

it('zec mainnet explorer url for tx', () => {
  const assertion = buildExplorerUrl(
    mockZecMainnetNetwork,
    'tx',
    zcashTransactionId,
    undefined,
  )
  expect(assertion).toEqual(
    `https://3xpl.com/zcash/transaction/${zcashTransactionId}`,
  )
})

it('zec mainnet explorer url for address', () => {
  const assertion = buildExplorerUrl(
    mockZecMainnetNetwork,
    'address',
    zcashAddress,
    undefined,
  )
  expect(assertion).toEqual(`https://3xpl.com/zcash/address/${zcashAddress}`)
})

it('zec testnet explorer url for tx', () => {
  const assertion = buildExplorerUrl(
    mockZecTestnetNetwork,
    'tx',
    zcashTransactionId,
    undefined,
  )
  expect(assertion).toEqual(
    `https://blockexplorer.one/zcash/testnet/tx/${zcashTransactionId}`,
  )
})

it('zec testnet explorer url for address', () => {
  const assertion = buildExplorerUrl(
    mockZecTestnetNetwork,
    'address',
    zcashAddress,
    undefined,
  )
  expect(assertion).toEqual(
    `https://blockexplorer.one/zcash/testnet/address/${zcashAddress}`,
  )
})

it('polkadot explorer url for address', () => {
  const assertion = buildExplorerUrl(
    mockPolkadotMainnetNetwork,
    'address',
    polkadotAddress,
    undefined,
  )
  expect(assertion).toEqual(
    `https://polkadot.subscan.io/account/${polkadotAddress}`,
  )
})

it('polkadot explorer url for tx', () => {
  const assertion = buildExplorerUrl(
    mockPolkadotMainnetNetwork,
    'tx',
    polkadotExtrinsicId,
    undefined,
  )
  expect(assertion).toEqual(
    `https://polkadot.subscan.io/extrinsic/${polkadotExtrinsicId}`,
  )
})

describe('openCrossSiteUrl', () => {
  beforeEach(() => {
    resetAPIProxy()
    mockPageOpenExplorer.mockClear()
    mockPanelOpenExplorer.mockClear()
  })

  afterEach(() => {
    resetAPIProxy()
  })

  // The panel and side panel must not use chrome.tabs, which would make the
  // load browser-initiated and attach SameSite=Strict cookies.
  it('opens through the panel handler when the panel proxy is active', () => {
    useExplorerHandler('panel')
    openCrossSiteUrl('https://etherscan.io/tx/0x1')
    expect(mockPanelOpenExplorer).toHaveBeenCalledWith({
      url: 'https://etherscan.io/tx/0x1',
    })
    expect(mockPageOpenExplorer).not.toHaveBeenCalled()
  })

  it('opens through the page handler when the page proxy is active', () => {
    useExplorerHandler('page')
    openCrossSiteUrl('https://etherscan.io/tx/0x1')
    expect(mockPageOpenExplorer).toHaveBeenCalledWith({
      url: 'https://etherscan.io/tx/0x1',
    })
    expect(mockPanelOpenExplorer).not.toHaveBeenCalled()
  })
})

describe('openBlockExplorerURL', () => {
  let alertSpy: jest.SpyInstance

  beforeEach(() => {
    resetAPIProxy()
    mockPageOpenExplorer.mockClear()
    mockPanelOpenExplorer.mockClear()
    useExplorerHandler('page')
    alertSpy = jest.spyOn(window, 'alert').mockImplementation(() => {})
  })

  afterEach(() => {
    alertSpy.mockRestore()
    resetAPIProxy()
  })

  it('opens the built explorer url through a handler', () => {
    openBlockExplorerURL({
      network: mockNetwork,
      type: 'tx',
      value: ethereumTransactionId,
    })()
    expect(mockPageOpenExplorer).toHaveBeenCalledWith({
      url: buildExplorerUrl(mockNetwork, 'tx', ethereumTransactionId),
    })
    expect(alertSpy).not.toHaveBeenCalled()
  })

  it('does nothing without a network', () => {
    openBlockExplorerURL({
      network: null,
      type: 'tx',
      value: ethereumTransactionId,
    })()
    expect(mockPageOpenExplorer).not.toHaveBeenCalled()
    expect(mockPanelOpenExplorer).not.toHaveBeenCalled()
    expect(alertSpy).not.toHaveBeenCalled()
  })

  it('alerts instead of opening when the explorer is missing', () => {
    openBlockExplorerURL({
      network: { ...mockNetwork, blockExplorerUrls: [] },
      type: 'tx',
      value: ethereumTransactionId,
    })()
    expect(mockPageOpenExplorer).not.toHaveBeenCalled()
    expect(alertSpy).toHaveBeenCalled()
  })

  it('alerts instead of opening when the value is missing', () => {
    openBlockExplorerURL({ network: mockNetwork, type: 'tx', value: '' })()
    expect(mockPageOpenExplorer).not.toHaveBeenCalled()
    expect(alertSpy).toHaveBeenCalled()
  })
})
