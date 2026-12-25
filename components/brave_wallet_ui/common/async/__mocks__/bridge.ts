// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import { assert } from 'chrome://resources/js/assert.js'

// redux
import type { AnyAction } from 'redux'

// types
import {
  AutofillCardSecrets,
  AutofillCardSummary,
  BraveWallet,
} from '../../../constants/types'
import { WalletActions } from '../../actions'
import type WalletApiProxy from '../../wallet_api_proxy'

// utils
import { getCoinFromTxDataUnion } from '../../../utils/network-utils'
import { deserializeTransaction } from '../../../utils/model-serialization-utils'
import { getAssetIdKey } from '../../../utils/asset-utils'
import Amount from '../../../utils/amount'

// mocks
import { mockedMnemonic } from '../../../stories/mock-data/user-accounts'
import {
  NativeAssetBalanceRegistry,
  mockAccount,
  mockCardanoAccount,
  mockEthAccount,
  mockFilecoinAccount,
  mockFilecoinMainnetNetwork,
  mockPolkadotAccount,
  mockSolanaAccount,
  mockSolanaMainnetNetwork,
} from '../../constants/mocks'
import {
  mockCardanoMainnetNetwork,
  mockEthMainnet,
  mockNetworks,
} from '../../../stories/mock-data/mock-networks'
import {
  mockAccountAssetOptions,
  mockBasicAttentionToken,
  mockErc20TokensList,
  mockErc721Token,
  mockMoonCatNFT,
  mockSplBat,
  mockSplNft,
  mockSplUSDC,
  mockTokensList,
} from '../../../stories/mock-data/mock-asset-options'
import {
  mockETHSwapTransaction,
  mockETHTokenSwapWithNativeValueTransaction,
  mockETHNativeTokenSendTransaction,
  mockFilSendTransaction,
  mockTransactionInfo,
  mockedErc20ApprovalTransaction,
} from '../../../stories/mock-data/mock-transaction-info'
import { findAccountByUniqueKey } from '../../../utils/account-utils'
import { mockNFTMetadata } from '../../../stories/mock-data/mock-nft-metadata'
import {
  coinMarketMockData, //
} from '../../../stories/mock-data/mock-coin-market-data'
import { mockUniswapOriginInfo } from '../../../stories/mock-data/mock-origin-info'
import { WalletApiDataOverrides } from '../../../constants/testing_types'
import {
  mockAddChainRequest,
  mockSignMessageError,
  mockSignMessageRequest,
  mockSwitchChainRequest,
} from '../../../stories/mock-data/mock-eth-requests'
import { TokenBalancesRegistry } from '../../slices/entities/token-balance.entity'
import {
  createEmptyTokenBalancesRegistry,
  getAccountAndChainBalancesFromRegistry,
  getBalanceFromRegistry,
} from '../../../utils/balance-utils'
import { unbiasedRandom } from '../../../utils/random-utils'
import { bigIntToUint128 } from '../../../utils/polkadot-utils'

export class MockedWalletApiProxy {
  /** used for simulating fired observers */
  store: { dispatch: (action: AnyAction) => void } | null = null

  defaultBaseCurrency: string = 'usd'
  selectedAccountId: BraveWallet.AccountId = mockAccount.accountId
  accountInfos: BraveWallet.AccountInfo[] = [
    mockAccount,
    mockEthAccount,
    mockSolanaAccount,
    mockFilecoinAccount,
    mockCardanoAccount,
  ]
  hiddenAccountInfos: BraveWallet.AccountInfo[] = []

  selectedNetwork: BraveWallet.NetworkInfo = mockEthMainnet

  chainIdsForCoins: Record<BraveWallet.CoinType, string> = {
    [BraveWallet.CoinType.ETH]: BraveWallet.MAINNET_CHAIN_ID,
    [BraveWallet.CoinType.SOL]: BraveWallet.SOLANA_MAINNET,
    [BraveWallet.CoinType.FIL]: BraveWallet.FILECOIN_MAINNET,
    [BraveWallet.CoinType.ADA]: BraveWallet.CARDANO_MAINNET,
  }

  chainsForCoins: Record<BraveWallet.CoinType, BraveWallet.NetworkInfo> = {
    [BraveWallet.CoinType.ETH]: mockEthMainnet,
    [BraveWallet.CoinType.SOL]: mockSolanaMainnetNetwork,
    [BraveWallet.CoinType.FIL]: mockFilecoinMainnetNetwork,
    [BraveWallet.CoinType.ADA]: mockCardanoMainnetNetwork,
  }

  networks: BraveWallet.NetworkInfo[] = mockNetworks

  blockchainTokens: BraveWallet.BlockchainToken[] = [
    ...mockErc20TokensList,
    mockErc721Token,
    mockSplNft,
    mockSplBat,
    mockSplUSDC,
  ]

  userAssets: BraveWallet.BlockchainToken[] = mockAccountAssetOptions
  isWalletCreated: boolean = true

  // Visa 4111111111111111 and Mastercard 5555555555554444 are the
  // standard test numbers, not real accounts.
  autofillCards: Array<AutofillCardSummary & AutofillCardSecrets> = [
    {
      id: 'card-1',
      nameOnCard: 'John Doe',
      lastFour: '1111',
      cardNumber: '4111111111111111',
      expirationDate: '08/2028',
      cvv: '123',
      cardProvider: 'Visa',
    },
    {
      id: 'card-2',
      nameOnCard: 'John Doe',
      lastFour: '4444',
      cardNumber: '5555555555554444',
      expirationDate: '03/2027',
      cvv: '321',
      cardProvider: 'Mastercard',
    },
  ]

  /**
   * balance = [accountAddress][chainId]
   */
  nativeBalanceRegistry: NativeAssetBalanceRegistry = {
    [mockAccount.address]: {
      [BraveWallet.MAINNET_CHAIN_ID]: '0', // 0 ETH
    },
  }

  tokenBalancesRegistry: TokenBalancesRegistry =
    createEmptyTokenBalancesRegistry()

  mockZeroExQuote = {
    buyAmount: '100032748',
    buyToken: '0xdac17f958d2ee523a2206206994597c13d831ec7',
    sellAmount: '100000000',
    sellToken: '0xa0b86991c6218b36c1d19d4a2e9eb0ce3606eb48',
    fees: {
      zeroExFee: undefined,
    },
    gas: '288095',
    gasPrice: '7062490000',
    liquidityAvailable: true,
    minBuyAmount: '99032421',
    route: {
      fills: [
        {
          from: '0xa0b86991c6218b36c1d19d4a2e9eb0ce3606eb48',
          to: '0xdac17f958d2ee523a2206206994597c13d831ec7',
          source: 'SolidlyV3',
          proportionBps: '10000',
        },
      ],
    },
    totalNetworkFee: '2034668056550000',
    allowanceTarget: '0x0000000000001fF3684f28c67538d4D072C22734',
  } as BraveWallet.ZeroExQuote

  mockZeroExTransaction = {
    allowanceTarget: '',
    price: '',
    guaranteedPrice: '',
    to: '',
    data: '',
    value: '',
    gas: '0',
    estimatedGas: '0',
    gasPrice: '0',
    protocolFee: '0',
    minimumProtocolFee: '0',
    buyTokenAddress: '',
    sellTokenAddress: '',
    buyAmount: '0',
    sellAmount: '0',
    sellTokenToEthRate: '1',
    buyTokenToEthRate: '1',
    estimatedPriceImpact: '0.0782',
    sources: [],
    fees: {
      zeroExFee: undefined,
    },
  }

  transactionInfos: BraveWallet.TransactionInfo[] = [
    deserializeTransaction(mockTransactionInfo),
    mockFilSendTransaction as BraveWallet.TransactionInfo,
    deserializeTransaction(mockedErc20ApprovalTransaction),
    deserializeTransaction(mockETHNativeTokenSendTransaction),
    mockETHSwapTransaction,
    mockETHTokenSwapWithNativeValueTransaction,
  ]

  // name service lookups
  requireOffchainConsent: number = BraveWallet.ResolveMethod.kAsk

  private pendingAddChainRequests = [mockAddChainRequest]
  private pendingSwitchChainRequests: BraveWallet.SwitchChainRequest[] = [
    mockSwitchChainRequest,
  ]

  private signSolTransactionsRequests =
    [] as BraveWallet.SignSolTransactionsRequest[]

  signMessageRequests: BraveWallet.SignMessageRequest[] = [
    mockSignMessageRequest,
  ]

  private signCardanoTransactionRequests =
    [] as BraveWallet.SignCardanoTransactionRequest[]

  private signPolkadotTransactionRequests =
    [] as BraveWallet.SignPolkadotTransactionRequest[]

  private polkadotSignRequestDetails: Record<
    number,
    BraveWallet.PolkadotSignRequestDetails | null
  > = {}

  constructor(overrides?: WalletApiDataOverrides | undefined) {
    this.applyOverrides(overrides)
  }

  applyOverrides(overrides?: WalletApiDataOverrides | undefined) {
    if (!overrides) {
      return
    }

    this.selectedAccountId =
      overrides.selectedAccountId ?? this.selectedAccountId
    this.chainIdsForCoins = overrides.chainIdsForCoins ?? this.chainIdsForCoins
    this.networks = overrides.networks ?? this.networks
    this.defaultBaseCurrency =
      overrides.defaultBaseCurrency ?? this.defaultBaseCurrency
    this.transactionInfos = overrides.transactionInfos ?? this.transactionInfos
    this.blockchainTokens = overrides.blockchainTokens ?? this.blockchainTokens
    this.userAssets = overrides.userAssets ?? this.userAssets
    this.accountInfos = overrides.accountInfos ?? this.accountInfos
    this.nativeBalanceRegistry =
      overrides.nativeBalanceRegistry ?? this.nativeBalanceRegistry
    this.tokenBalancesRegistry =
      overrides.tokenBalanceRegistry ?? this.tokenBalancesRegistry
    this.signSolTransactionsRequests =
      overrides.signSolTransactionsRequests ?? this.signSolTransactionsRequests
    this.signCardanoTransactionRequests =
      overrides.signCardanoTransactionRequests
      ?? this.signCardanoTransactionRequests
    this.signPolkadotTransactionRequests =
      overrides.signPolkadotTransactionRequests
      ?? this.signPolkadotTransactionRequests
    this.polkadotSignRequestDetails =
      overrides.polkadotSignRequestDetails ?? this.polkadotSignRequestDetails
    this.signMessageRequests =
      overrides.signMessageRequests ?? this.signMessageRequests
    this.isWalletCreated = overrides.isWalletCreated ?? this.isWalletCreated
  }

  blockchainRegistry: Partial<
    InstanceType<typeof BraveWallet.BlockchainRegistryInterface>
  > = {
    getAllTokens: async (chainId: string, coin: number) => {
      return {
        tokens: this.blockchainTokens.filter(
          (t) => t.chainId === chainId && t.coin === coin,
        ),
      }
    },

    getTokenByAddress: async (
      chainId: string,
      coin: BraveWallet.CoinType,
      address: string,
    ) => {
      return {
        token:
          this.blockchainTokens.find(
            (t) =>
              t.chainId === chainId
              && t.coin === coin
              && t.contractAddress.toLowerCase() === address.toLowerCase(),
          ) ?? null,
      }
    },
  }

  braveWalletService: Partial<
    InstanceType<typeof BraveWallet.BraveWalletServiceInterface>
  > = {
    getUserAssets: async (chainId: string, coin: BraveWallet.CoinType) => {
      return {
        tokens: this.userAssets.filter(
          (t) => t.chainId === chainId && t.coin === coin,
        ),
      }
    },
    getDefaultBaseCurrency: async () => ({
      currency: this.defaultBaseCurrency,
    }),
    setDefaultBaseCurrency: async (currency: string) => {
      this.defaultBaseCurrency = currency
    },
    getNetworkForSelectedAccountOnActiveOrigin: async (activeOriginSpec) => {
      return { network: this.selectedNetwork }
    },
    isBase58EncodedSolanaPubkey: async (key) => {
      return {
        result: true,
      }
    },
    getBalanceScannerSupportedChains: async () => {
      return {
        chainIds: this.networks.map((n) => n.chainId),
      }
    },
    ensureSelectedAccountForChain: async (coin, chainId) => {
      const foundAccount = findAccountByUniqueKey(
        this.accountInfos,
        this.selectedAccountId.uniqueKey,
      )

      return {
        accountId:
          foundAccount?.accountId.coin === coin
            ? foundAccount.accountId
            : (this.accountInfos.find((a) => a.accountId.coin === coin)
                ?.accountId ?? null),
      }
    },
    setNetworkForSelectedAccountOnActiveOrigin: async (
      activeOriginSpec,
      chainId,
    ) => {
      if (this.selectedNetwork.chainId === chainId) {
        return {
          success: true,
        }
      }

      const net = this.networks.find((n) => n.chainId === chainId)

      if (net) {
        this.selectedNetwork = net
      }

      return {
        success: !!net,
      }
    },
    getPendingAddSuggestTokenRequests: async () => {
      return {
        requests: [
          {
            dappOriginInfo: mockUniswapOriginInfo,
            token: mockBasicAttentionToken,
          },
        ],
      }
    },
    removeUserAsset: async (token) => {
      const tokenId = getAssetIdKey(token)
      this.userAssets = this.userAssets.filter(
        (t) => getAssetIdKey(t) !== tokenId,
      )
      return {
        success: true,
      }
    },
    addUserAsset: async (token) => {
      this.userAssets = this.userAssets.concat(token)
      return {
        success: true,
      }
    },
    setUserAssetVisible: async (token, visible) => {
      const tokenId = getAssetIdKey(token)
      this.userAssets = this.userAssets.map((t) =>
        getAssetIdKey(t) === tokenId ? { ...t, visible } : t,
      )
      return { success: true }
    },
    getPendingSignSolTransactionsRequests: async () => {
      return {
        requests: this.signSolTransactionsRequests,
      }
    },
    notifySignSolTransactionsRequestProcessed: (
      approved,
      id,
      hwSignatures,
      error,
    ) => {
      this.signSolTransactionsRequests =
        this.signSolTransactionsRequests.filter((req) => req.id !== id)
    },
    getPendingSignCardanoTransactionRequests: async () => {
      return {
        requests: this.signCardanoTransactionRequests,
      }
    },
    getPendingSignMessageRequests: async () => {
      return {
        requests: this.signMessageRequests,
      }
    },
    getPendingSignMessageErrors: async () => {
      return {
        errors: [mockSignMessageError],
      }
    },
    getNetworkForAccountOnActiveOrigin: async (
      activeOriginSpec: string,
      account: BraveWallet.AccountId,
    ) => {
      if (account.coin === BraveWallet.CoinType.SOL) {
        return { network: mockSolanaMainnetNetwork }
      }
      return { network: mockEthMainnet }
    },

    writeToClipboard: async (text: string, isConfidential: boolean) => {
      return {
        data: true,
      }
    },
  }

  swapService: Partial<InstanceType<typeof BraveWallet.SwapServiceInterface>> =
    {
      getTransaction: async (
        params: BraveWallet.SwapTransactionParamsUnion,
      ): Promise<{
        response: BraveWallet.SwapTransactionUnion | null
        error: BraveWallet.SwapErrorUnion | null
        errorString: string
      }> => {
        const { zeroExTransactionParams } = params
        if (!zeroExTransactionParams) {
          return {
            response: null,
            error: null,
            errorString: 'missing params',
          }
        }

        return {
          error: null,
          response: {
            zeroExTransaction: {
              to: '0x7f6cee965959295cc64d0e6c00d99d6532d8e86b',
              data: '0xdeadbeef',
              gas: '288079',
              gasPrice: '4837860000',
              value: '0',
            },
            jupiterTransaction: undefined,
            gate3Route: undefined,
          },
          errorString: '',
        }
      },

      getQuote: async (
        params: BraveWallet.SwapQuoteParams,
      ): Promise<{
        response: BraveWallet.SwapQuoteUnion | null
        fees: BraveWallet.SwapFees | null
        error: BraveWallet.SwapErrorUnion | null
        errorString: string
      }> => ({
        response: {
          zeroExQuote: this.mockZeroExQuote,
          jupiterQuote: undefined,
          gate3Quote: undefined,
        },
        fees: {
          feeParam: '0.00875',
          feePct: '0.875',
          discountPct: '0',
          effectiveFeePct: '0.875',
          discountCode: BraveWallet.SwapDiscountCode.kNone,
        },
        error: null,
        errorString: '',
      }),
    }

  meldIntegrationService: Partial<
    InstanceType<typeof BraveWallet.MeldIntegrationServiceInterface>
  > = {
    getFiatCurrencies: async () => ({
      fiatCurrencies: [
        {
          currencyCode: 'usd',
          name: 'United States Currency',
          symbolImageUrl: '',
        },
      ],
      error: null,
    }),
    getCryptoCurrencies: async () => ({
      cryptoCurrencies: [],
      error: null,
    }),
  }

  keyringService: Partial<
    InstanceType<typeof BraveWallet.KeyringServiceInterface>
  > = {
    getAllAccounts: async (): Promise<{
      allAccounts: BraveWallet.AllAccountsInfo
    }> => {
      const selectedAccount = findAccountByUniqueKey(
        this.accountInfos,
        this.selectedAccountId.uniqueKey,
      )
      assert(selectedAccount)
      const allAccounts: BraveWallet.AllAccountsInfo = {
        accounts: this.accountInfos,
        selectedAccount: selectedAccount,
        ethDappSelectedAccount: selectedAccount,
        solDappSelectedAccount: mockSolanaAccount,
        adaDappSelectedAccount: mockCardanoAccount,
        dotDappSelectedAccount: mockPolkadotAccount,
      }
      return { allAccounts }
    },
    getHiddenAccounts: async () => {
      return {
        accounts: this.hiddenAccountInfos,
      }
    },
    validatePassword: async (password: string) => ({
      result: password === 'password',
    }),
    verifyMnemonicForRecovery: async () => ({
      result: BraveWallet.RecoverWalletResult.kSuccess,
    }),
    recoverWallet: async () => ({
      result: BraveWallet.RecoverWalletResult.kSuccess,
    }),
    lock: () => {
      this.store?.dispatch(WalletActions.locked())
      alert('wallet locked')
    },
    encodePrivateKeyForExport: async (
      accountId: BraveWallet.AccountId,
      password: string,
    ) =>
      password === 'password'
        ? { privateKey: 'secret-private-key' }
        : { privateKey: '' },
    getWalletMnemonic: async (password) => {
      return password === 'password'
        ? { mnemonic: mockedMnemonic }
        : { mnemonic: '' }
    },
    getChecksumEthAddress: async (address) => {
      return {
        checksumAddress: address.toLocaleLowerCase(),
      }
    },
    setSelectedAccount: async (accountId) => {
      const validId = !!this.accountInfos.find(
        (a) => a.accountId.uniqueKey === accountId.uniqueKey,
      )

      if (validId) {
        this.selectedAccountId = accountId
      } else {
        console.log('invalid id: ' + accountId.uniqueKey)
      }

      return {
        success: validId,
      }
    },
    addHiddenAccount: async (accountId) => {
      const accountToHide = this.accountInfos.find(
        (a) => a.accountId.uniqueKey === accountId.uniqueKey,
      )
      if (!accountToHide) {
        return { success: false }
      }
      this.accountInfos = this.accountInfos.filter(
        (a) => a.accountId.uniqueKey !== accountId.uniqueKey,
      )
      if (
        !this.hiddenAccountInfos.some(
          (a) => a.accountId.uniqueKey === accountId.uniqueKey,
        )
      ) {
        this.hiddenAccountInfos = [...this.hiddenAccountInfos, accountToHide]
      }
      return { success: true }
    },
    canHideAccount: async (accountId) => {
      const account = this.accountInfos.find(
        (a) => a.accountId.uniqueKey === accountId.uniqueKey,
      )
      if (
        !account
        || account.accountId.kind !== BraveWallet.AccountKind.kDerived
      ) {
        return { canHide: false }
      }

      const keyringDerivedAccounts = this.accountInfos.filter(
        (a) =>
          a.accountId.kind === BraveWallet.AccountKind.kDerived
          && a.accountId.keyringId === account.accountId.keyringId,
      )

      return {
        canHide:
          keyringDerivedAccounts.length > 1
          && keyringDerivedAccounts[0].accountId.uniqueKey
            !== account.accountId.uniqueKey,
      }
    },
    removeHiddenAccounts: async (accountIds) => {
      const requestedKeys = new Set(accountIds.map((a) => a.uniqueKey))
      const accountsToUnhide = this.hiddenAccountInfos.filter((a) =>
        requestedKeys.has(a.accountId.uniqueKey),
      )
      if (accountsToUnhide.length === 0) {
        return { success: false }
      }

      this.hiddenAccountInfos = this.hiddenAccountInfos.filter(
        (a) => !requestedKeys.has(a.accountId.uniqueKey),
      )
      for (const accountToUnhide of accountsToUnhide) {
        if (
          !this.accountInfos.some(
            (a) =>
              a.accountId.uniqueKey === accountToUnhide.accountId.uniqueKey,
          )
        ) {
          this.accountInfos = [...this.accountInfos, accountToUnhide]
        }
      }
      return { success: true }
    },
    unlock: async (password) => {
      return { success: password === 'password' }
    },
    generateMnemonic: async (wordCount: number) => {
      if (wordCount !== 12 && wordCount !== 24) {
        return { mnemonic: null }
      }
      const words = mockedMnemonic.split(' ')
      return {
        mnemonic:
          wordCount === 24 ? [...words, ...words].join(' ') : mockedMnemonic,
      }
    },
    createWalletWithMnemonic: async (mnemonic: string) => {
      return { mnemonic }
    },
    createWallet: async () => {
      return { mnemonic: mockedMnemonic }
    },
    createDefaultAccountsForSelectedNetworks: async () => {
      return { accountInfos: this.accountInfos }
    },
  }

  ethTxManagerProxy: Partial<
    InstanceType<typeof BraveWallet.EthTxManagerProxyInterface>
  > = {
    getGasEstimation1559: async () => {
      return {
        estimation: {
          slowMaxPriorityFeePerGas: '0',
          slowMaxFeePerGas: '0',
          avgMaxPriorityFeePerGas: '0',
          avgMaxFeePerGas: '0',
          fastMaxPriorityFeePerGas: '0',
          fastMaxFeePerGas: '0',
          baseFeePerGas: '0',
        } as BraveWallet.GasEstimation1559 | null,
      }
    },
  }

  assetRatioService: Partial<
    InstanceType<typeof BraveWallet.AssetRatioServiceInterface>
  > = {
    getPrice: async (requests, vsCurrency) => {
      return {
        success: true,
        values: requests.map((request) => {
          const isBat =
            (request.address || '').toLowerCase()
            === mockBasicAttentionToken.contractAddress.toLowerCase()
          return {
            percentageChange24h: '1',
            coin: request.coin,
            chainId: request.chainId,
            address: request.address || '',
            vsCurrency,
            cacheStatus: BraveWallet.Gate3CacheStatus.kHit,
            source: BraveWallet.AssetPriceSource.kCoingecko,
            price: isBat ? '0.10' : '3873.78',
          }
        }),
      }
    },
    getPriceHistory: async (_asset, _vsAsset, _timeframe) => {
      const isBat =
        (_asset || '').toLowerCase()
        === mockBasicAttentionToken.contractAddress.toLowerCase()
      return {
        success: true,
        values: [
          {
            date: { msec: 0 },
            price: isBat ? '0.09' : '3500',
          },
          {
            date: { msec: 1 },
            price: isBat ? '0.10' : '3873.78',
          },
        ],
      }
    },
    getCoinMarkets: async (vsAsset: string, limit: number) => {
      return {
        success: true,
        values: coinMarketMockData,
      }
    },
  }

  jsonRpcService: Partial<
    InstanceType<typeof BraveWallet.JsonRpcServiceInterface>
  > = {
    addHiddenNetwork: async (coin, chainId) => {
      return { success: true }
    },
    removeHiddenNetwork: async (coin, chainId) => {
      return { success: true }
    },
    getAllNetworks: async () => {
      return {
        allNetworks: {
          networks: this.networks,
          customChainIds: [],
          hiddenChainIds: [],
          ankrChainIds: [],
          swapChainIds: [],
        },
      }
    },
    getDefaultChainId: async (coin) => {
      return { chainId: this.chainIdsForCoins[coin] }
    },
    getNetwork: async (coin) => {
      return { network: this.chainsForCoins[coin] }
    },
    setNetwork: async (chainId, coin, origin) => {
      this.chainIdsForCoins[coin] = chainId
      const foundNetwork = this.networks.find(
        (net) => net.chainId === chainId && net.coin === coin,
      )

      if (!foundNetwork) {
        throw new Error(
          `Could net find a mocked network to use for chainId: ${
            chainId //
          } & coin: ${
            coin //
          }`,
        )
      }

      this.chainsForCoins[coin] = foundNetwork
      return { success: true }
    },
    getPendingAddChainRequests: async () => {
      return {
        requests: this.pendingAddChainRequests,
      }
    },
    addEthereumChainRequestCompleted: (chainId, approved) => {
      this.pendingAddChainRequests = this.pendingAddChainRequests.filter(
        (req) => req.networkInfo.chainId !== chainId,
      )
    },
    getPendingSwitchChainRequests: async () => {
      return {
        requests: this.pendingSwitchChainRequests,
      }
    },
    notifySwitchChainRequestProcessed: (requestId, approved) => {
      const request = this.pendingSwitchChainRequests.find(
        (req) => req.requestId === requestId,
      )

      if (request) {
        this.pendingSwitchChainRequests =
          this.pendingSwitchChainRequests.filter(
            (req) => req.requestId !== requestId,
          )
        this.braveWalletService.setNetworkForSelectedAccountOnActiveOrigin?.(
          request.dappOriginInfo.originSpec,
          request.chainId,
        )
      }
    },
    // Native asset balances
    getBalance: async (address: string, coin: number, chainId: string) => {
      return {
        balance: this.nativeBalanceRegistry?.[address]?.[chainId] || '0',
        error: 0,
        errorMessage: '',
      }
    },
    getSolanaBalance: async (pubkey: string, chainId: string) => {
      const balance = BigInt(this.nativeBalanceRegistry[pubkey]?.[chainId] ?? 0)
      return {
        balance,
        error: 0,
        errorMessage: '',
      }
    },
    // Token balances
    getERC20TokenBalance: async (contract, address, chainId) => {
      const accountUniqueId = this.accountInfos.find(
        (a) => a.address === address,
      )?.accountId.uniqueKey

      if (!accountUniqueId) {
        throw new Error('account not found for address: ' + address)
      }

      return {
        balance: getBalanceFromRegistry({
          accountUniqueId,
          chainId,
          contractAddress: contract,
          registry: this.tokenBalancesRegistry,
          tokenId: '',
          coin: BraveWallet.CoinType.ETH,
          zcashTokenType: BraveWallet.ZCashTokenType.kNone,
        }),
        error: 0,
        errorMessage: '',
      }
    },
    getERC721TokenBalance: async (
      contractAddress,
      tokenId,
      accountAddress,
      chainId,
    ) => {
      const accountUniqueId = this.accountInfos.find(
        (a) => a.address === accountAddress,
      )?.accountId.uniqueKey

      if (!accountUniqueId) {
        throw new Error('account not found for address: ' + accountAddress)
      }

      return {
        balance: getBalanceFromRegistry({
          accountUniqueId,
          chainId,
          contractAddress,
          registry: this.tokenBalancesRegistry,
          tokenId,
          coin: BraveWallet.CoinType.ETH,
          zcashTokenType: BraveWallet.ZCashTokenType.kNone,
        }),
        error: 0,
        errorMessage: '',
      }
    },
    getERC1155TokenBalance: async (
      contractAddress,
      tokenId,
      accountAddress,
      chainId,
    ) => {
      const accountUniqueId = this.accountInfos.find(
        (a) => a.address === accountAddress,
      )?.accountId.uniqueKey

      if (!accountUniqueId) {
        throw new Error('account not found for address: ' + accountAddress)
      }

      return {
        balance: getBalanceFromRegistry({
          accountUniqueId,
          chainId,
          contractAddress,
          registry: this.tokenBalancesRegistry,
          tokenId,
          coin: BraveWallet.CoinType.ETH,
          zcashTokenType: BraveWallet.ZCashTokenType.kNone,
        }),
        error: 0,
        errorMessage: '',
      }
    },
    getSPLTokenAccountBalance: async (
      walletAddress,
      tokenMintAddress,
      chainId,
    ) => {
      const accountUniqueId = this.accountInfos.find(
        (a) => a.address === walletAddress,
      )?.accountId.uniqueKey

      if (!accountUniqueId) {
        throw new Error('account not found for address: ' + walletAddress)
      }

      const tokenInfo =
        this.userAssets.find((t) => t.contractAddress === tokenMintAddress)
        || this.blockchainTokens.find(
          (t) => t.contractAddress === tokenMintAddress,
        )

      if (!tokenInfo) {
        throw new Error('token not found for mint address: ' + tokenMintAddress)
      }

      const amount = getBalanceFromRegistry({
        accountUniqueId,
        chainId,
        contractAddress: tokenMintAddress,
        registry: this.tokenBalancesRegistry,
        tokenId: '',
        coin: BraveWallet.CoinType.SOL,
        zcashTokenType: BraveWallet.ZCashTokenType.kNone,
      })

      return {
        amount: amount,
        decimals: tokenInfo.decimals,
        uiAmountString: amount,
        error: 0,
        errorMessage: '',
      }
    },
    getSPLTokenBalances: async (pubkey, chainId) => {
      const accountUniqueId = this.accountInfos.find(
        (a) => a.address === pubkey,
      )?.accountId.uniqueKey

      if (!accountUniqueId) {
        throw new Error('account not found for address: ' + pubkey)
      }

      const tokenBalances = getAccountAndChainBalancesFromRegistry({
        accountUniqueId,
        chainId,
        registry: this.tokenBalancesRegistry,
      })

      const balances = Object.keys(tokenBalances).map((tokenIdentifier) => {
        const token =
          this.blockchainTokens.find(
            (t) => getAssetIdKey(t) === tokenIdentifier,
          ) || this.userAssets.find((t) => getAssetIdKey(t) === tokenIdentifier)

        if (!token) {
          throw new Error(
            'token not found for token identifier: ' + tokenIdentifier,
          )
        }

        const amount = getBalanceFromRegistry({
          accountUniqueId,
          chainId,
          coin: BraveWallet.CoinType.SOL,
          contractAddress: token.contractAddress,
          registry: this.tokenBalancesRegistry,
          tokenId: '',
          zcashTokenType: BraveWallet.ZCashTokenType.kNone,
        })

        return {
          amount: amount,
          decimals: token.decimals,
          mint: token.contractAddress,
          uiAmount: amount,
        }
      })
      return {
        balances,
        error: 0,
        errorMessage: '',
      }
    },
    getERC20TokenBalances: async (contracts, address, chainId) => {
      const account = this.accountInfos.find((a) => a.address === address)

      if (!account) {
        throw new Error('account not found for address: ' + address)
      }

      const accountUniqueId = account.accountId.uniqueKey

      const balancesByAssetId = getAccountAndChainBalancesFromRegistry({
        accountUniqueId,
        chainId,
        registry: this.tokenBalancesRegistry,
      })

      const balances = contracts.map((contract) => {
        const assetId = getAssetIdKey({
          contractAddress: contract,
          coin: account.accountId.coin,
          chainId,
          tokenId: '', // ERC20,
          zcashTokenType: BraveWallet.ZCashTokenType.kNone,
        })

        if (!balancesByAssetId[assetId]) {
          throw new Error('balance not found for contract address: ' + contract)
        }

        return {
          balance: balancesByAssetId[assetId] || '0',
          contractAddress: contract,
        }
      })

      return {
        balances,
        error: 0,
        errorMessage: '',
      }
    },
    getNftBalances: async (walletAddress, nftIdentifiers) => {
      const account = this.accountInfos.find((a) => a.address === walletAddress)

      if (!account) {
        throw new Error('account not found for address: ' + walletAddress)
      }

      const accountUniqueId = account.accountId.uniqueKey
      const balances = nftIdentifiers.map((id) => {
        const token =
          this.blockchainTokens.find(
            (t) =>
              getAssetIdKey(t)
              === getAssetIdKey({
                ...id,
                chainId: t.chainId,
                coin: account.accountId.coin,
                zcashTokenType: BraveWallet.ZCashTokenType.kNone,
              }),
          )
          || this.userAssets.find(
            (t) =>
              getAssetIdKey(t)
              === getAssetIdKey({
                ...id,
                chainId: t.chainId,
                coin: account.accountId.coin,
                zcashTokenType: BraveWallet.ZCashTokenType.kNone,
              }),
          )

        if (!token) {
          throw new Error('token not found for contract address: ' + id)
        }

        const amount = getBalanceFromRegistry({
          accountUniqueId,
          chainId: id.chainId.chainId,
          contractAddress: id.contractAddress,
          registry: this.tokenBalancesRegistry,
          tokenId: id.tokenId,
          coin: id.chainId.coin,
          zcashTokenType: BraveWallet.ZCashTokenType.kNone,
        })

        return BigInt(amount)
      })

      return {
        balances,
        errorMessage: '',
      }
    },
    // Allowances
    getERC20TokenAllowance: async (
      contract,
      ownerAddress,
      spenderAddress,
      chainId,
    ) => {
      return {
        allowance: '1000000000000000000', // 1 unit
        error: BraveWallet.ProviderError.kSuccess,
        errorMessage: '',
      }
    },
    getNftMetadatas: async (nftIdentifiers) => {
      const metadatas: BraveWallet.NftMetadata[] = nftIdentifiers.map((id) => {
        const mockedMetadata = mockNFTMetadata.find((d) => {
          return (
            d.contractInformation.address === id.contractAddress
            && new Amount(d.tokenID).toHex() === new Amount(id.tokenId).toHex()
          )
        })

        if (!mockedMetadata) {
          throw new Error(
            `metadata not found for ${id.contractAddress}-${id.tokenId}`,
          )
        }

        return {
          name: mockedMetadata.contractInformation.name,
          description: mockedMetadata.contractInformation.description,
          image: mockedMetadata.imageURL || '',
          externalUrl: '',
          attributes: [
            {
              traitType: 'mocked trait name',
              value: '100%',
            },
          ],
          imageData: '',
          backgroundColor: 'green',
          animationUrl: mockedMetadata.animationURL || '',
          youtubeUrl: 'youtube.com',
          collection: mockedMetadata.collection?.name || '',
        }
      })

      return {
        errorMessage: metadatas.length ? '' : 'metadata not found',
        metadatas,
      }
    },
    // name service lookups
    setEnsOffchainLookupResolveMethod(method) {
      this.requireOffchainConsent = method
    },
    ensGetEthAddr: async (domain) => {
      return {
        address: `0x1234abcd1234${domain}`,
        error: 0,
        errorMessage: '',
        requireOffchainConsent:
          this.requireOffchainConsent !== BraveWallet.ResolveMethod.kEnabled,
      }
    },
    snsGetSolAddr: async (domain) => {
      return {
        address: `s1abcd1234567890${domain}`,
        error: 0,
        errorMessage: '',
      }
    },
    unstoppableDomainsGetWalletAddr: async (domain, token) => {
      return {
        address: `0x${token?.chainId}abcd${domain}`,
        error: 0,
        errorMessage: '',
      }
    },

    getEthTokenInfo: async (contractAddress, chainId) => {
      // handle error case
      if (contractAddress === '0xInvalidToken') {
        return {
          token: null,
          error: BraveWallet.ProviderError.kResourceNotFound,
          errorMessage: 'token not found',
        }
      }

      const foundToken = mockTokensList.find(
        (t) => t.contractAddress === contractAddress,
      )

      const metadata = mockNFTMetadata.find((meta) => {
        return meta.contractInformation.address === contractAddress
      })

      return {
        token: {
          contractAddress,
          chainId,
          coin: BraveWallet.CoinType.ETH,
          name:
            metadata?.collection?.name
            || metadata?.contractInformation?.name
            || foundToken?.name
            || 'Mocked Token',
          symbol: foundToken?.symbol || 'MTK',
          decimals: foundToken?.decimals || 18,
          coingeckoId: foundToken?.coingeckoId || 'mocked-token',
          isErc20: true,
          isErc721: false,
          isErc1155: false,
          splTokenProgram: BraveWallet.SPLTokenProgram.kUnsupported,
          isNft: false,
          isCompressed: false,
          tokenId: '',
          logo: '',
          isSpam: false,
          visible: false,
          zcashTokenType: BraveWallet.ZCashTokenType.kNone,
        },
        error: 0,
        errorMessage: '',
      }
    },
    getERC721OwnerOf: async (contract, tokenId, chainId) => {
      if (contract === mockMoonCatNFT.contractAddress) {
        return { ownerAddress: mockAccount.address, error: 0, errorMessage: '' }
      }
      return {
        error: 0,
        errorMessage: '',
        ownerAddress: '0xDeadBeef',
      }
    },

    ankrGetAccountBalances: async (accountAddress, chainIds) => {
      const account = this.accountInfos.find(
        (a) => a.address === accountAddress,
      )

      if (!account) {
        throw new Error('account not found for address: ' + accountAddress)
      }

      const accountUniqueId = account.accountId.uniqueKey

      const tokens = this.userAssets.filter(
        (t) =>
          t.coin === account.accountId.coin
          && chainIds.some((c) => c.chainId === t.chainId),
      )

      const balances: BraveWallet.AnkrAssetBalance[] = tokens.map((token) => {
        const balance = getBalanceFromRegistry({
          accountUniqueId,
          chainId: token.chainId,
          contractAddress: token.contractAddress,
          registry: this.tokenBalancesRegistry,
          tokenId: token.tokenId,
          coin: token.coin,
          zcashTokenType: token.zcashTokenType,
        })
        const priceUsd = unbiasedRandom(0.00000001, 100_000)
        return {
          asset: token,
          balance: balance,
          balanceUsd: new Amount(balance).times(priceUsd).toString(),
          formattedBalance: new Amount(balance).format(),
          priceUsd: priceUsd.toString(),
        }
      })

      return {
        balances,
        error: 0,
        errorMessage: '',
      }
    },
    getCode: async (address, coin, chain) => {
      return {
        bytecode: '',
        error: 0,
        errorMessage: '',
      }
    },
  }

  solanaTxManagerProxy: Partial<
    InstanceType<typeof BraveWallet.SolanaTxManagerProxyInterface>
  > = {
    getSolanaTxFeeEstimation: async (chainId, txMetaId) => {
      return {
        error: 0,
        errorMessage: '',
        fee: {
          baseFee: BigInt(0),
          computeUnits: 0,
          feePerComputeUnit: BigInt(0),
        },
      }
    },
  }

  walletHandler: Partial<
    InstanceType<typeof BraveWallet.WalletHandlerInterface>
  > = {
    getWalletInfo: async (): Promise<{
      walletInfo: BraveWallet.WalletInfo
    }> => {
      return {
        walletInfo: {
          isFilecoinLedgerEnabled: true,
          isBitcoinEnabled: true,
          isBitcoinImportEnabled: true,
          isBitcoinLedgerEnabled: true,
          isZCashEnabled: true,
          isCardanoEnabled: true,
          isPolkadotEnabled: true,
          isWalletBackedUp: true,
          isWalletCreated: this.isWalletCreated,
          isWalletLocked: false,
          isAnkrBalancesFeatureEnabled: false,
          isTransactionSimulationsFeatureEnabled: true,
          isZCashShieldedTransactionsEnabled: false,
          isZCashIronwoodEnabled: false,
          enabledCoins: [
            BraveWallet.CoinType.BTC,
            BraveWallet.CoinType.ZEC,
            BraveWallet.CoinType.ETH,
            BraveWallet.CoinType.FIL,
            BraveWallet.CoinType.SOL,
            BraveWallet.CoinType.ADA,
            BraveWallet.CoinType.DOT,
          ],
          isCardanoDappSupportEnabled: false,
          isPolkadotDappSupportEnabled: false,
          isCardStackUiEnabled: false,
        },
      }
    },
  }

  // Only bound when the UI is running as the panel, so the endpoints that read
  // it are expected to handle it being absent. It is stubbed here anyway, since
  // the panel stories render the panel.
  panelHandler: Partial<
    InstanceType<typeof BraveWallet.PanelHandlerInterface>
  > = {
    showUI: () => {},
    closeUI: () => {},
    closeSidePanel: () => {},
    focus: () => {},
    getPolkadotSignRequestDetails: async (requestId: number) => {
      return {
        details: this.polkadotSignRequestDetails[requestId] ?? null,
      }
    },
  }

  txService: Partial<InstanceType<typeof BraveWallet.TxServiceInterface>> = {
    getAllTransactionInfo: async (coinType, chainId, from) => {
      // return all txs if filters are null
      if (coinType === null && chainId === null && from === null) {
        return {
          transactionInfos: this.transactionInfos,
        }
      }

      const filteredTxs = this.transactionInfos.filter((tx) => {
        if (from && coinType !== null) {
          const txCoinType = getCoinFromTxDataUnion(tx.txDataUnion)

          return (
            // match from address + cointype
            txCoinType === coinType
            && tx.fromAccountId.uniqueKey === from.uniqueKey
            // match chain id (if set)
            && (chainId !== null ? tx.chainId === chainId : true)
          )
        }

        return (
          // match chain id
          chainId !== null ? tx.chainId === chainId : true
        )
      })

      return {
        transactionInfos: filteredTxs,
      }
    },

    getTransactionInfo: async (coinType: number, txMetaId: string) => {
      const foundTx = this.transactionInfos.find(
        (tx) =>
          getCoinFromTxDataUnion(tx.txDataUnion) === coinType
          && tx.id === txMetaId,
      )
      return {
        transactionInfo: foundTx || null,
      }
    },
  }

  braveWalletIpfsService: Partial<
    InstanceType<typeof BraveWallet.IpfsServiceInterface>
  > = {
    translateToGatewayURL: async function (url: string) {
      return {
        translatedUrl: url,
      }
    },
  }

  polkadotWalletService: Partial<
    InstanceType<typeof BraveWallet.PolkadotWalletServiceInterface>
  > = {
    getPendingSignPolkadotTransactionRequests: async () => {
      return {
        requests: this.signPolkadotTransactionRequests,
      }
    },
    notifySignPolkadotTransactionRequestProcessed: (approved, id, error) => {
      this.signPolkadotTransactionRequests =
        this.signPolkadotTransactionRequests.filter((req) => req.id !== id)
    },
    getCompatibleNetworks: async (accountId) => {
      const account = this.accountInfos.find(
        (item) => item.accountId.uniqueKey === accountId.uniqueKey,
      )
      if (!account || account.accountId.coin !== BraveWallet.CoinType.DOT) {
        return { networks: [] }
      }

      let chainId = ''
      switch (account.accountId.keyringId) {
        case BraveWallet.KeyringId.kPolkadotMainnet:
        case BraveWallet.KeyringId.kPolkadotImport:
          chainId = BraveWallet.POLKADOT_MAINNET
          break
        case BraveWallet.KeyringId.kPolkadotTestnet:
        case BraveWallet.KeyringId.kPolkadotImportTestnet:
          chainId = BraveWallet.POLKADOT_TESTNET
          break
        default:
          break
      }

      if (!chainId) {
        return { networks: [] }
      }

      return {
        networks: this.networks.filter(
          (network) =>
            network.coin === BraveWallet.CoinType.DOT
            && network.chainId === chainId,
        ),
      }
    },
    getAddress: async (accountId, chainId) => {
      const account = this.accountInfos.find(
        (item) => item.accountId.uniqueKey === accountId.uniqueKey,
      )
      if (!account || account.accountId.coin !== BraveWallet.CoinType.DOT) {
        return { address: null, errorMessage: 'invalid account' }
      }

      const { networks } =
        await this.polkadotWalletService.getCompatibleNetworks!(accountId)
      const isCompatible = (networks ?? []).some(
        (network) =>
          network.chainId === chainId
          && network.coin === BraveWallet.CoinType.DOT,
      )

      if (!isCompatible) {
        return { address: null, errorMessage: 'incompatible network' }
      }

      return { address: account.address, errorMessage: null }
    },
    getAccountBalance: async (accountId, chainId) => {
      const account = this.accountInfos.find(
        (item) => item.accountId.uniqueKey === accountId.uniqueKey,
      )
      if (!account || account.accountId.coin !== BraveWallet.CoinType.DOT) {
        return { account: null, errorMessage: 'invalid account' }
      }

      const free = bigIntToUint128(
        BigInt(
          getBalanceFromRegistry({
            accountUniqueId: accountId.uniqueKey,
            chainId,
            contractAddress: '',
            registry: this.tokenBalancesRegistry,
            tokenId: '',
            coin: BraveWallet.CoinType.DOT,
            zcashTokenType: BraveWallet.ZCashTokenType.kNone,
          }),
        ),
      )

      const zero = bigIntToUint128(BigInt(0))

      return {
        account: {
          nonce: 0,
          consumers: 0,
          providers: 1,
          sufficients: 0,
          data: { free, reserved: zero, frozen: zero, flags: zero },
        },
        errorMessage: null,
      }
    },
    // Returns one balance per requested asset id, in the requested order.
    getAssetAccountBalances: async (accountId, assetIds, chainId) => {
      const account = this.accountInfos.find(
        (item) => item.accountId.uniqueKey === accountId.uniqueKey,
      )
      if (!account || account.accountId.coin !== BraveWallet.CoinType.DOT) {
        return { assetAccounts: [], errorMessage: 'invalid account' }
      }

      return {
        assetAccounts: assetIds.map((assetId) => ({
          balance: bigIntToUint128(
            BigInt(
              getBalanceFromRegistry({
                accountUniqueId: accountId.uniqueKey,
                chainId,
                // DOT asset tokens are keyed by their (decimal) asset id.
                contractAddress: String(assetId),
                registry: this.tokenBalancesRegistry,
                tokenId: '',
                coin: BraveWallet.CoinType.DOT,
                zcashTokenType: BraveWallet.ZCashTokenType.kNone,
              }),
            ),
          ),
        })),
        errorMessage: null,
      }
    },
  }

  zcashWalletService: Partial<
    InstanceType<typeof BraveWallet.ZCashWalletServiceInterface>
  > = {
    getChainTipStatus: async (_accountId) => {
      return {
        status: {
          chainTip: 7687104,
          latestScannedBlock: 2687104,
        },
        errorMessage: null,
      }
    },
    getZCashAccountInfo: async (_accountId) => {
      return {
        accountInfo: {
          nextTransparentReceiveAddress: {
            addressString: 't1mockedtransparentreceiveaddress',
            keyId: {
              account: 0,
              change: 0,
              index: 0,
            },
          },
          nextTransparentChangeAddress: {
            addressString: 't1mockedtransparentchangeaddress',
            keyId: {
              account: 0,
              change: 1,
              index: 0,
            },
          },
          accountShieldBirthday: undefined,
          unifiedAddress: undefined,
          orchardAddress: undefined,
          orchardInternalAddress: undefined,
        },
      }
    },
    getBalance: async (_accountId) => {
      return {
        balance: null,
        errorMessage: null,
      }
    },
    makeAccountShielded: async (_accountId, _accountBirthdayBlock) => {
      return {
        errorMessage: null,
      }
    },
    resetSyncState: async (_accountId) => {
      return {
        errorMessage: null,
      }
    },
    resetSyncStateToIronwoodActivation: async (_accountId) => {
      return {
        errorMessage: null,
      }
    },
  }

  // Rewards card freeze state. No core API yet. A missing id is not frozen.
  frozenRewardsCardIds = new Set<string>()

  getIsRewardsCardFrozen = async (cardId: string) => {
    return this.frozenRewardsCardIds.has(cardId)
  }

  freezeRewardsCard = async (cardId: string) => {
    this.frozenRewardsCardIds.add(cardId)
    return true
  }

  unfreezeRewardsCard = async (cardId: string) => {
    this.frozenRewardsCardIds.delete(cardId)
    return true
  }

  // The list response is the summary only. The card number and CVV are
  // returned from getAutofillCardSecrets.
  getAutofillCards = async (): Promise<AutofillCardSummary[]> => {
    return this.autofillCards.map((card) => ({
      id: card.id,
      nameOnCard: card.nameOnCard,
      lastFour: card.lastFour,
      expirationDate: card.expirationDate,
      cardProvider: card.cardProvider,
    }))
  }

  getAutofillCardSecrets = async (
    id: string,
  ): Promise<AutofillCardSecrets | undefined> => {
    const card = this.autofillCards.find((item) => item.id === id)
    if (!card) {
      return undefined
    }
    return {
      cardNumber: card.cardNumber,
      cvv: card.cvv,
    }
  }

  setMockedQuote(newQuote: typeof this.mockZeroExQuote) {
    this.mockZeroExQuote = newQuote
  }

  setMockedTransactionPayload(newTx: typeof this.mockZeroExTransaction) {
    this.mockZeroExTransaction = newTx
  }

  setMockedStore = (newStore: typeof this.store) => {
    this.store = newStore
  }
}

let apiProxy: Partial<WalletApiProxy> | undefined

export function getAPIProxy(): Partial<WalletApiProxy> {
  if (!apiProxy) {
    apiProxy = new MockedWalletApiProxy() as unknown as Partial<WalletApiProxy>
      & MockedWalletApiProxy
  }
  return apiProxy
}

export function getMockedAPIProxy(): WalletApiProxy & MockedWalletApiProxy {
  return getAPIProxy() as unknown as WalletApiProxy & MockedWalletApiProxy
}

export function resetAPIProxy(overrides?: WalletApiDataOverrides | undefined) {
  apiProxy = new MockedWalletApiProxy(
    overrides,
  ) as unknown as Partial<WalletApiProxy> & MockedWalletApiProxy
}

export default getAPIProxy
