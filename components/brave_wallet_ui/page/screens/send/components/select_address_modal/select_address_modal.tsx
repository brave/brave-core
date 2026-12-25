// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { skipToken } from '@reduxjs/toolkit/query/react'
import Icon from '@brave/nala/react/icon'
import ProgressRing from '@brave/nala/react/progressRing'
import Tooltip from '@brave/nala/react/tooltip'

// Selectors
import {
  useSafeUISelector,
  useSafeWalletSelector,
} from '../../../../../common/hooks/use-safe-selector'
import { WalletSelectors, UISelectors } from '../../../../../common/selectors'

// Types
import {
  BraveWallet,
  AddressMessageInfo,
  AddressMessageInfoIds,
  CoinTypesMap,
} from '../../../../../constants/types'

// Queries
import {
  useAccountsQuery,
  useGetCombinedTokensListQuery,
  useReceiveAddressQuery,
} from '../../../../../common/slices/api.slice.extra'
import {
  useEnableEnsOffchainLookupMutation,
  useGenerateReceiveAddressMutation,
  useGetAddressFromNameServiceUrlQuery,
  useGetEthAddressChecksumQuery,
  useGetFVMAddressQuery,
  useGetIsBase58EncodedSolPubkeyQuery,
  useGetPolkadotAddressesForNetworkQuery,
  useGetZCashAccountInfoQuery,
  useGetZCashTransactionTypeQuery,
  useLazyGetPolkadotAddressForNetworkQuery,
  useValidatePolkadotAddressQuery,
} from '../../../../../common/slices/api.slice'

// Utils
import {
  isValidBtcAddress,
  isValidEVMAddress,
  isValidFilAddress,
  isValidCardanoAddress,
} from '../../../../../utils/address-utils'

// Messages
import {
  FEVMAddressConversionMessage,
  InvalidAddressMessage,
  HasNoDomainAddressMessage,
  AddressValidationMessages,
} from '../../send-ui-messages'

// Utils
import { getLocale } from '../../../../../../common/locale'
import { endsWithAny } from '../../../../../utils/string-utils'
import {
  findTokenByContractAddress,
  getAssetIdKey,
  isShieldedToken,
} from '../../../../../utils/asset-utils'
import { isFVMAccount } from '../../../../../utils/account-utils'
import { isEnsSupportedNetwork } from '../../../../../utils/network-utils'

// Constants
import {
  supportedENSExtensions,
  supportedSNSExtensions,
  supportedUDExtensions,
} from '../../../../../common/constants/domain-extensions'

// Components
import {
  PopupModal, //
} from '../../../../../components/desktop/popup-modals/index'
import {
  AddressMessage, //
} from '../../components/address-message/address-message'
import {
  AccountListItem, //
} from '../account_list_item/account_list_item'
import { ChecksumInfo } from './checksum_info'

// Styled Components
import {
  Row,
  Column,
  VerticalSpace,
  Text,
} from '../../../../../components/shared/style'
import {
  Wrapper,
  ScrollContainer,
  LabelText,
  AddressInput,
  AddressButton,
  WalletIcon,
  AddressButtonText,
  DomainLoadIcon,
  SearchBoxContainer,
  PasteButton,
} from './select_address_modal.style'

// wallet page api proxy
import getWalletPageApiProxy from '../../../../../page/wallet_page_api_proxy'

interface Props {
  onClose: () => void
  selectedNetwork: BraveWallet.NetworkInfo | undefined
  fromAccountId: BraveWallet.AccountId | undefined
  selectedAsset: BraveWallet.BlockchainToken | undefined
  toAddressOrUrl: string
  setToAddressOrUrl: (address: string) => void
  setResolvedDomainAddress: (address: string) => void
}

export const SelectAddressModal = React.forwardRef<HTMLDivElement, Props>(
  (props: Props, forwardedRef) => {
    const {
      onClose,
      fromAccountId,
      selectedNetwork,
      selectedAsset,
      toAddressOrUrl,
      setToAddressOrUrl,
      setResolvedDomainAddress,
    } = props

    // Mutations
    const [enableEnsOffchainLookup] = useEnableEnsOffchainLookupMutation()
    const [generateReceiveAddress, { isLoading: isGeneratingAddress }] =
      useGenerateReceiveAddressMutation()
    const [getPolkadotAddressForNetwork] =
      useLazyGetPolkadotAddressForNetworkQuery()

    // State
    const [searchValue, setSearchValue] = React.useState<string>(
      toAddressOrUrl ?? '',
    )
    const [showChecksumInfo, setShowChecksumInfo] =
      React.useState<boolean>(false)
    const [isOffChainEnsWarningDismissed, dismissOffchainEnsWarning] =
      React.useState<boolean>(false)

    // Queries
    const { accounts } = useAccountsQuery()
    const { data: fullTokenList } = useGetCombinedTokensListQuery()

    // Domain name lookup Queries
    const selectedSendAssetId = selectedAsset
      ? getAssetIdKey(selectedAsset)
      : null

    const lowercaseSearchValue = searchValue.toLowerCase()

    const isEnsName =
      !!lowercaseSearchValue
      && endsWithAny(supportedENSExtensions, lowercaseSearchValue)
    const isEnsNetworkSupported =
      selectedNetwork !== undefined && isEnsSupportedNetwork(selectedNetwork)
    // An ENS name on a network where the wallet can't resolve it, such as Solana.
    const isEnsOnUnsupportedNetwork =
      isEnsName && selectedNetwork !== undefined && !isEnsNetworkSupported

    const searchValueHasValidExtension = lowercaseSearchValue
      ? endsWithAny(supportedUDExtensions, lowercaseSearchValue)
        || (selectedAsset?.coin === BraveWallet.CoinType.SOL
          && endsWithAny(supportedSNSExtensions, lowercaseSearchValue))
        || (isEnsNetworkSupported && isEnsName)
      : false

    const {
      data: nameServiceInfo,
      isFetching: isSearchingForDomain,
      isError: hasNameServiceError = false,
    } = useGetAddressFromNameServiceUrlQuery(
      searchValueHasValidExtension
        ? {
            tokenId: selectedSendAssetId,
            // preventing additional lookups for address casing changes
            url: lowercaseSearchValue,
            coin: selectedNetwork?.coin,
            chainId: selectedNetwork?.chainId,
          }
        : skipToken,
    )

    const resolvedDomainAddress =
      searchValueHasValidExtension
      && !hasNameServiceError
      && nameServiceInfo?.address
        ? nameServiceInfo.address
        : ''

    const showEnsOffchainWarning =
      nameServiceInfo?.requireOffchainConsent || false

    // Memos
    const accountsByNetwork = React.useMemo(() => {
      if (!selectedNetwork || !fromAccountId) {
        return []
      }

      if (fromAccountId.coin === BraveWallet.CoinType.FIL) {
        const filecoinAccounts = accounts.filter(
          (account) => account.accountId.keyringId === fromAccountId?.keyringId,
        )
        const fevmAccounts = accounts.filter(
          (account) => account.accountId.coin === BraveWallet.CoinType.ETH,
        )
        return filecoinAccounts.concat(fevmAccounts)
      }

      // TODO(apaymyshev): for bitcoin should allow sending to my account, but
      // from different keyring (i.e. segwit -> taproot)
      // https://github.com/brave/brave-browser/issues/29262
      return accounts.filter(
        (account) =>
          account.accountId.keyringId === fromAccountId.keyringId
          || (selectedAsset?.contractAddress === ''
            && isFVMAccount(account, selectedNetwork)),
      )
    }, [accounts, selectedNetwork, fromAccountId, selectedAsset])

    const isDotSend =
      fromAccountId?.coin === BraveWallet.CoinType.DOT && !!selectedNetwork

    const polkadotAccountIds = React.useMemo(
      () =>
        isDotSend
          ? accountsByNetwork
              .filter((a) => a.accountId.coin === BraveWallet.CoinType.DOT)
              .map((a) => a.accountId)
          : [],
      [accountsByNetwork, isDotSend],
    )

    // We build a map that keys an account's uniqueKey to the chain-correct
    // version of an account's address for the purposes of display/search. This
    // is because each network in Polkadot can use a custom ss58 prefix and we
    // need this to be reflected in the UI.
    const { data: polkadotAddressesByUniqueKey = {} } =
      useGetPolkadotAddressesForNetworkQuery(
        isDotSend && polkadotAccountIds.length > 0
          ? {
              accountIds: polkadotAccountIds,
              chainId: selectedNetwork.chainId,
            }
          : skipToken,
      )

    // For DOT, the from-account address must use the network-specific ss58
    // prefix. Skip the generic receive-address query (which would return the
    // account's default keyring-prefixed address) and resolve it from the
    // Polkadot address map below instead.
    const { receiveAddress: nonPolkadotFromAddress } = useReceiveAddressQuery(
      fromAccountId?.coin === BraveWallet.CoinType.DOT
        ? undefined
        : fromAccountId,
    )

    const fromAccountAddress =
      isDotSend && fromAccountId
        ? polkadotAddressesByUniqueKey[fromAccountId.uniqueKey]
        : nonPolkadotFromAddress

    const filteredAccounts = React.useMemo(() => {
      const lowerSearch = searchValue.toLocaleLowerCase()
      return accountsByNetwork.filter((account) => {
        const polkadotAddress =
          polkadotAddressesByUniqueKey[account.accountId.uniqueKey]
        return (
          account.accountId.address.toLocaleLowerCase().startsWith(lowerSearch)
          || account.name.toLowerCase().startsWith(lowerSearch)
          || (polkadotAddress
            && polkadotAddress.toLocaleLowerCase().startsWith(lowerSearch))
        )
      })
    }, [accountsByNetwork, searchValue, polkadotAddressesByUniqueKey])

    const evmAddressesForFVMTranslation = React.useMemo(
      () =>
        accountsByNetwork
          .filter(
            (account) => account.accountId.coin === BraveWallet.CoinType.ETH,
          )
          .map((account) => account.accountId.address),
      [accountsByNetwork],
    )

    const { data: fevmTranslatedAddresses } = useGetFVMAddressQuery(
      selectedNetwork
        && selectedNetwork?.coin === BraveWallet.CoinType.FIL
        && evmAddressesForFVMTranslation.length
        ? {
            coin: selectedNetwork.coin,
            addresses: evmAddressesForFVMTranslation,
            isMainNet: selectedNetwork.chainId === BraveWallet.FILECOIN_MAINNET,
          }
        : skipToken,
    )

    const trimmedSearchValue = searchValue.trim()
    const isValidEvmAddress = isValidEVMAddress(trimmedSearchValue)

    const { data: ethAddressChecksum = '' } = useGetEthAddressChecksumQuery(
      isValidEvmAddress ? trimmedSearchValue : skipToken,
    )

    const showFilecoinFEVMWarning =
      fromAccountId?.coin === BraveWallet.CoinType.FIL
        ? trimmedSearchValue.startsWith('0x')
          && !validateETHAddress(trimmedSearchValue, ethAddressChecksum)
        : false

    const { data: isBase58 = false } = useGetIsBase58EncodedSolPubkeyQuery(
      fromAccountId?.coin === BraveWallet.CoinType.SOL && trimmedSearchValue
        ? trimmedSearchValue
        : skipToken,
    )

    const {
      data: getZCashTransactionTypeResult = {
        txType: BraveWallet.ZCashTxType.kUnknown,
        error: BraveWallet.ZCashAddressError.kNoError,
      },
    } = useGetZCashTransactionTypeQuery(
      fromAccountId
        && selectedNetwork
        && fromAccountId.coin === BraveWallet.CoinType.ZEC
        && trimmedSearchValue
        ? {
            accountId: fromAccountId,
            fromTokenType:
              selectedAsset?.zcashTokenType ?? BraveWallet.ZCashTokenType.kNone,
            address: trimmedSearchValue,
          }
        : skipToken,
    )

    const {
      data: getPolkadotAddressValidationResult = BraveWallet
        .PolkadotValidationStatus.kNoError,
    } = useValidatePolkadotAddressQuery(
      fromAccountId
        && selectedNetwork
        && fromAccountId.coin === BraveWallet.CoinType.DOT
        && trimmedSearchValue
        ? {
            chainId: selectedNetwork.chainId,
            address: trimmedSearchValue,
          }
        : skipToken,
    )

    const addressMessageId: AddressMessageInfoIds | undefined =
      React.useMemo(() => {
        return processAddressOrUrl({
          addressOrUrl: trimmedSearchValue,
          fromAccountAddress,
          ethAddressChecksum,
          isBase58,
          coinType: fromAccountId?.coin ?? BraveWallet.CoinType.ETH,
          token: selectedAsset,
          zcashAddressError: getZCashTransactionTypeResult.error,
          polkadotAddressError: getPolkadotAddressValidationResult,
          fullTokenList,
          hasNameServiceError,
          isValidExtension: searchValueHasValidExtension,
          isEnsOnUnsupportedNetwork,
          isSearchingForDomain,
          resolvedDomainAddress,
          showEnsOffchainWarning,
          isOffChainEnsWarningDismissed,
        })
      }, [
        trimmedSearchValue,
        fromAccountAddress,
        fromAccountId?.coin,
        ethAddressChecksum,
        isBase58,
        selectedAsset,
        getZCashTransactionTypeResult,
        fullTokenList,
        hasNameServiceError,
        searchValueHasValidExtension,
        isEnsOnUnsupportedNetwork,
        isSearchingForDomain,
        resolvedDomainAddress,
        showEnsOffchainWarning,
        isOffChainEnsWarningDismissed,
        getPolkadotAddressValidationResult,
      ])

    const addressMessageInformation = React.useMemo(() => {
      return getAddressMessageInfo({
        showFilecoinFEVMWarning,
        fevmTranslatedAddresses,
        toAddressOrUrl: searchValue,
        messageId: addressMessageId,
        coinType: fromAccountId?.coin,
      })
    }, [
      showFilecoinFEVMWarning,
      fevmTranslatedAddresses,
      searchValue,
      addressMessageId,
      fromAccountId?.coin,
    ])

    const showAddressMessage =
      (addressMessageInformation
        && addressMessageInformation.id
          === AddressMessageInfoIds.sameAddressError
        && filteredAccounts.length !== 0)
      || (!isSearchingForDomain
        && addressMessageInformation
        && filteredAccounts.length === 0)

    // Methods
    const onSelectAccount = React.useCallback(
      async (account: BraveWallet.AccountInfo, shieldedAddress?: string) => {
        if (shieldedAddress) {
          setToAddressOrUrl(shieldedAddress)
          setResolvedDomainAddress('')
          onClose()
          return
        }
        if (
          account.accountId.coin === BraveWallet.CoinType.BTC
          || account.accountId.coin === BraveWallet.CoinType.ZEC
          || account.accountId.coin === BraveWallet.CoinType.ADA
        ) {
          const generatedAddress = await generateReceiveAddress(
            account.accountId,
          ).unwrap()
          setToAddressOrUrl(generatedAddress)
        } else if (
          account.accountId.coin === BraveWallet.CoinType.DOT
          && selectedNetwork
        ) {
          const address = await getPolkadotAddressForNetwork({
            accountId: account.accountId,
            chainId: selectedNetwork.chainId,
          }).unwrap()
          setToAddressOrUrl(address)
        } else {
          setToAddressOrUrl(account.address)
        }
        setResolvedDomainAddress('')
        onClose()
      },
      [
        setToAddressOrUrl,
        generateReceiveAddress,
        getPolkadotAddressForNetwork,
        selectedNetwork,
        onClose,
        setResolvedDomainAddress,
      ],
    )

    const onSelectAddress = React.useCallback(
      (address: string) => {
        setToAddressOrUrl(address)
        setResolvedDomainAddress(resolvedDomainAddress)
        onClose()
      },
      [
        setToAddressOrUrl,
        setResolvedDomainAddress,
        resolvedDomainAddress,
        onClose,
      ],
    )

    const onENSConsent = React.useCallback(() => {
      enableEnsOffchainLookup()
      dismissOffchainEnsWarning(true)
    }, [enableEnsOffchainLookup])

    const onPaste = React.useCallback(async () => {
      const text = await navigator.clipboard.readText()
      if (text !== '') {
        setSearchValue(text)
      }
    }, [])

    const onScanQRCode = React.useCallback(async () => {
      const { address } = await getWalletPageApiProxy().pageHandler.scanQRCode()
      if (address !== '') {
        setSearchValue(address)
      }
    }, [])

    const isIOS = useSafeUISelector(UISelectors.isIOS)

    if (showChecksumInfo) {
      return (
        <PopupModal
          onClose={onClose}
          onBack={() => setShowChecksumInfo(false)}
          title=''
          width='560px'
          height='90vh'
          ref={forwardedRef}
        >
          <ChecksumInfo />
        </PopupModal>
      )
    }

    // render
    return (
      <PopupModal
        onClose={onClose}
        title={getLocale(S.BRAVE_WALLET_CHOOSE_RECIPIENT)}
        width='560px'
        height='90vh'
        ref={forwardedRef}
      >
        <Wrapper
          fullWidth={true}
          justifyContent='flex-start'
        >
          <SearchBoxContainer
            fullWidth={true}
            padding='0px 40px'
            margin='0px 0px 16px 0px'
          >
            <Row
              width='100%'
              justifyContent='flex-start'
              padding='0px 4px'
              marginBottom={4}
            >
              <LabelText
                textSize='12px'
                isBold={true}
              >
                {getLocale(S.BRAVE_WALLET_SEND_TO)}
              </LabelText>
            </Row>
            <AddressInput
              value={searchValue}
              onInput={(e) => setSearchValue(e.value)}
              placeholder={getLocale(
                S.BRAVE_WALLET_ADDRESS_OR_DOMAIN_PLACEHOLDER,
              )}
              type='text'
              disabled={isGeneratingAddress}
            >
              <Row slot='right-icon'>
                <Tooltip text={getLocale(S.BRAVE_WALLET_PASTE_FROM_CLIPBOARD)}>
                  <PasteButton onClick={onPaste}>
                    <Icon name='copy-plain-text' />
                  </PasteButton>
                </Tooltip>
                {isIOS && (
                  <PasteButton onClick={onScanQRCode}>
                    <Icon name='qr-code' />
                  </PasteButton>
                )}
              </Row>
            </AddressInput>
          </SearchBoxContainer>
          {isGeneratingAddress ? (
            <Column
              fullHeight
              fullWidth
            >
              <ProgressRing mode='indeterminate' />
            </Column>
          ) : (
            <ScrollContainer
              fullWidth={true}
              justifyContent='flex-start'
            >
              {filteredAccounts.length !== 0 && (
                <>
                  <Row
                    width='100%'
                    justifyContent='flex-start'
                    padding='0px 8px'
                    marginBottom={4}
                  >
                    <LabelText
                      textSize='12px'
                      isBold={true}
                    >
                      {getLocale(S.BRAVE_WALLET_MY_ADDRESSES)}
                    </LabelText>
                  </Row>
                  {filteredAccounts.map((account) => (
                    <AccountGroupItem
                      key={account.accountId.uniqueKey}
                      account={account}
                      onSelectAccount={onSelectAccount}
                      fromAccountId={fromAccountId}
                      selectedAsset={selectedAsset}
                      accountAlias={
                        fevmTranslatedAddresses?.[account.accountId.address]
                      }
                      addressOverride={
                        polkadotAddressesByUniqueKey[
                          account.accountId.uniqueKey
                        ]
                      }
                    />
                  ))}
                </>
              )}
              {isSearchingForDomain && (
                <Row margin='26px 0px 0px 0px'>
                  <DomainLoadIcon />
                  <Text
                    textSize='14px'
                    isBold={false}
                    textColor='secondary'
                  >
                    {getLocale(S.BRAVE_WALLET_SEARCHING_FOR_DOMAIN)}
                  </Text>
                </Row>
              )}
              {filteredAccounts.length === 0
                && !isSearchingForDomain
                && !showEnsOffchainWarning
                && addressMessageInformation?.type !== 'error' && (
                  <AddressButton onClick={() => onSelectAddress(searchValue)}>
                    <WalletIcon />
                    <Column alignItems='flex-start'>
                      <AddressButtonText
                        textSize='14px'
                        isBold={true}
                        textColor='primary'
                        textAlign='left'
                      >
                        {searchValue}
                      </AddressButtonText>
                      {searchValueHasValidExtension && (
                        <AddressButtonText
                          textSize='14px'
                          isBold={false}
                          textColor='secondary'
                          textAlign='left'
                        >
                          {resolvedDomainAddress}
                        </AddressButtonText>
                      )}
                    </Column>
                  </AddressButton>
                )}
              {showAddressMessage && (
                <>
                  <VerticalSpace space='8px' />
                  <AddressMessage
                    addressMessageInfo={addressMessageInformation}
                    onClickEnableENSOffchain={
                      addressMessageInformation.id
                      === AddressMessageInfoIds.ensOffchainLookupWarning
                        ? onENSConsent
                        : undefined
                    }
                    onClickHowToSolve={
                      addressMessageInformation.id
                        === AddressMessageInfoIds.invalidChecksumError
                      || addressMessageInformation.id
                        === AddressMessageInfoIds.missingChecksumWarning
                        ? () => setShowChecksumInfo(true)
                        : undefined
                    }
                  />
                </>
              )}
            </ScrollContainer>
          )}
        </Wrapper>
      </PopupModal>
    )
  },
)

interface AccountsListProps {
  account: BraveWallet.AccountInfo
  onSelectAccount: (
    account: BraveWallet.AccountInfo,
    shieldedAddress?: string,
  ) => void
  selectedAsset?: BraveWallet.BlockchainToken
  fromAccountId?: BraveWallet.AccountId
  accountAlias?: string
  addressOverride?: string
}

export const AccountGroupItem = (props: AccountsListProps) => {
  const {
    account,
    onSelectAccount,
    selectedAsset,
    fromAccountId,
    accountAlias,
    addressOverride,
  } = props

  // Selectors
  const isZCashShieldedTransactionsEnabled = useSafeWalletSelector(
    WalletSelectors.isZCashShieldedTransactionsEnabled,
  )
  const isZCashIronwoodEnabled = useSafeWalletSelector(
    WalletSelectors.isZCashIronwoodEnabled,
  )

  // Queries
  const { data: zcashAccountInfo } = useGetZCashAccountInfoQuery(
    isZCashShieldedTransactionsEnabled
      && account.accountId.coin === BraveWallet.CoinType.ZEC
      ? account.accountId
      : skipToken,
  )

  // Computed
  const isShieldedAccount =
    isZCashShieldedTransactionsEnabled
    && !!zcashAccountInfo
    && !!zcashAccountInfo.accountShieldBirthday
  const isFromAccount = account.accountId.uniqueKey === fromAccountId?.uniqueKey
  const isOrchardToken =
    selectedAsset?.zcashTokenType === BraveWallet.ZCashTokenType.kOrchard
  const isIronwoodToken =
    selectedAsset?.zcashTokenType === BraveWallet.ZCashTokenType.kIronwood
  // Orchard -> ironwood migration is only possible when the ironwood feature is
  // enabled, so the shielded address is offered for orchard funds only then.
  const canMigrateOrchardToIronwood = isOrchardToken && isZCashIronwoodEnabled

  // The from-account is a recipient when sending between pools:
  // - transparent address: orchard or ironwood (unshield)
  // - shielded address: transparent (shield) or orchard (migrate, ironwood only)
  // Sending ironwood to the from-account's own shielded address is a no-op, so
  // that combination is disabled below. Other accounts keep accepting ironwood
  // (ironwood -> ironwood), but never orchard (no cross-account migration).
  return (
    <>
      <AccountListItem
        account={account}
        onClick={() => onSelectAccount(account)}
        isDisabled={
          !(selectedAsset && isShieldedToken(selectedAsset)) && isFromAccount
        }
        isSelected={isFromAccount}
        addressOverride={
          account.accountId.coin === BraveWallet.CoinType.ZEC
          && zcashAccountInfo
            ? zcashAccountInfo.nextTransparentReceiveAddress.addressString
            : addressOverride
        }
        accountAlias={accountAlias}
      />
      {zcashAccountInfo && isShieldedAccount && (
        <AccountListItem
          account={account}
          onClick={() =>
            onSelectAccount(account, zcashAccountInfo.orchardInternalAddress)
          }
          isDisabled={
            isFromAccount
              ? isIronwoodToken || (isOrchardToken && !isZCashIronwoodEnabled)
              : isOrchardToken
          }
          isSelected={canMigrateOrchardToIronwood && isFromAccount}
          isShielded={true}
          addressOverride={
            account.accountId.coin === BraveWallet.CoinType.ZEC
            && zcashAccountInfo
              ? zcashAccountInfo.orchardInternalAddress
              : undefined
          }
          accountAlias={undefined}
        />
      )}
    </>
  )
}

function getAddressMessageInfo({
  fevmTranslatedAddresses,
  showFilecoinFEVMWarning,
  toAddressOrUrl,
  messageId,
  coinType,
}: {
  showFilecoinFEVMWarning: boolean
  fevmTranslatedAddresses: Record<string, string> | undefined
  toAddressOrUrl: string
  messageId: AddressMessageInfoIds | undefined
  coinType: BraveWallet.CoinType | undefined
}): AddressMessageInfo | undefined {
  if (showFilecoinFEVMWarning) {
    return {
      ...FEVMAddressConversionMessage,
      placeholder: fevmTranslatedAddresses?.[toAddressOrUrl],
    }
  }
  if (
    messageId === AddressMessageInfoIds.invalidAddressError
    // Checking for not undefined here since BTC coinType is 0
    // which is a falsey value.
    && coinType !== undefined
  ) {
    return {
      ...InvalidAddressMessage,
      placeholder: CoinTypesMap[coinType],
    }
  }
  if (
    messageId === AddressMessageInfoIds.hasNoDomainAddress
    // Checking for not undefined here since BTC coinType is 0
    // which is a falsey value.
    && coinType !== undefined
  ) {
    return {
      ...HasNoDomainAddressMessage,
      placeholder: CoinTypesMap[coinType],
    }
  }

  return AddressValidationMessages.find((message) => message.id === messageId)
}

const validateETHAddress = (address: string, checksumAddress: string) => {
  if (!isValidEVMAddress(address)) {
    return AddressMessageInfoIds.invalidAddressError
  }

  if (checksumAddress === address) {
    return undefined
  }

  if ([address.toLowerCase(), address.toUpperCase()].includes(address)) {
    return AddressMessageInfoIds.missingChecksumWarning
  }

  return AddressMessageInfoIds.invalidChecksumError
}

const processEthereumAddress = (
  addressOrUrl: string,
  token: BraveWallet.BlockchainToken | undefined,
  checksumAddress: string,
) => {
  if (
    token
    && (token.chainId === BraveWallet.FILECOIN_ETHEREUM_MAINNET_CHAIN_ID
      || token.chainId === BraveWallet.FILECOIN_ETHEREUM_TESTNET_CHAIN_ID)
    && isValidFilAddress(addressOrUrl)
  ) {
    return undefined
  }

  return validateETHAddress(addressOrUrl, checksumAddress)
}

const processZCashAddress = (
  zcashAddressError: BraveWallet.ZCashAddressError,
) => {
  if (zcashAddressError === BraveWallet.ZCashAddressError.kNoError) {
    return undefined
  }
  if (
    zcashAddressError === BraveWallet.ZCashAddressError.kInvalidUnifiedAddress
  ) {
    return AddressMessageInfoIds.zcashInvalidUnifiedAddressError
  }
  if (
    zcashAddressError === BraveWallet.ZCashAddressError.kInvalidRecipientType
    || zcashAddressError
      === BraveWallet.ZCashAddressError.kIronwoodRecipientNotSupported
  ) {
    return AddressMessageInfoIds.zcashInvalidRecipientTypeError
  }
  if (
    zcashAddressError
    === BraveWallet.ZCashAddressError.kInvalidTransparentAddress
  ) {
    return AddressMessageInfoIds.zcashInvalidTransparentAddressError
  }
  if (
    zcashAddressError
    === BraveWallet.ZCashAddressError
      .kInvalidUnifiedAddressMissingTransparentPart
  ) {
    return AddressMessageInfoIds.zcashInvalidUnifiedAddressMissingTransparentPartError
  }
  if (
    zcashAddressError
    === BraveWallet.ZCashAddressError.kInvalidUnifiedAddressMissingOrchardPart
  ) {
    return AddressMessageInfoIds.zcashInvalidUnifiedAddressMissingOrchardPartError
  }
  if (
    zcashAddressError
    === BraveWallet.ZCashAddressError.kInvalidAddressNetworkMismatch
  ) {
    return AddressMessageInfoIds.zcashInvalidAddressNetworkMismatchError
  }

  return AddressMessageInfoIds.invalidAddressError
}

const processPolkadotAddress = (
  polkadotAddressError: BraveWallet.PolkadotValidationStatus,
) => {
  if (polkadotAddressError === BraveWallet.PolkadotValidationStatus.kNoError) {
    return undefined
  }
  if (
    polkadotAddressError === BraveWallet.PolkadotValidationStatus.kInvalidPrefix
  ) {
    return AddressMessageInfoIds.polkadotInvalidPrefixError
  }
  if (
    polkadotAddressError
    === BraveWallet.PolkadotValidationStatus.kInvalidAddressFormat
  ) {
    return AddressMessageInfoIds.invalidAddressError
  }

  return AddressMessageInfoIds.invalidAddressError
}

const processFilecoinAddress = (addressOrUrl: string, checksum: string) => {
  const valueToLowerCase = addressOrUrl.toLowerCase()

  // If value starts with 0x, will check if it's a valid address
  if (valueToLowerCase.startsWith('0x')) {
    return validateETHAddress(addressOrUrl, checksum)
  }

  if (!isValidFilAddress(valueToLowerCase)) {
    return AddressMessageInfoIds.invalidAddressError
  }

  // Default
  return undefined
}

const processSolanaAddress = (isBase58Encoded: boolean | undefined) => {
  // Check if value is a Base58 Encoded Solana Pubkey
  if (!isBase58Encoded) {
    return AddressMessageInfoIds.invalidAddressError
  }

  return undefined
}

const processBitcoinAddress = (addressOrUrl: string, testnet: boolean) => {
  if (!isValidBtcAddress(addressOrUrl, testnet)) {
    return AddressMessageInfoIds.invalidAddressError
  }

  return undefined
}

const processCardanoAddress = (addressOrUrl: string, testnet: boolean) => {
  if (!isValidCardanoAddress(addressOrUrl, testnet)) {
    return AddressMessageInfoIds.invalidAddressError
  }

  return undefined
}

const processDomainLookupResponseWarning = (
  urlHasValidExtension: boolean,
  isEnsOnUnsupportedNetwork: boolean,
  resolvedAddress: string | undefined,
  hasDomainLookupError: boolean,
  showEnsOffchainWarning: boolean,
  isOffChainEnsWarningDismissed: boolean,
  fromAccountAddress?: string,
) => {
  if (showEnsOffchainWarning && !isOffChainEnsWarningDismissed) {
    return AddressMessageInfoIds.ensOffchainLookupWarning
  }

  if (isEnsOnUnsupportedNetwork) {
    return AddressMessageInfoIds.ensUnsupportedNetwork
  }

  if (!urlHasValidExtension) {
    return AddressMessageInfoIds.invalidDomainExtension
  }

  if (hasDomainLookupError || !resolvedAddress) {
    return AddressMessageInfoIds.hasNoDomainAddress
  }

  // If found address is the same as the selectedAccounts Wallet Address
  if (
    fromAccountAddress
    && resolvedAddress.toLowerCase() === fromAccountAddress.toLowerCase()
  ) {
    return AddressMessageInfoIds.sameAddressError
  }

  return undefined
}

function processAddressOrUrl({
  addressOrUrl,
  fromAccountAddress,
  ethAddressChecksum,
  isBase58,
  coinType,
  zcashAddressError,
  polkadotAddressError,
  token,
  fullTokenList,
  isValidExtension,
  isEnsOnUnsupportedNetwork,
  resolvedDomainAddress,
  isSearchingForDomain,
  hasNameServiceError,
  showEnsOffchainWarning,
  isOffChainEnsWarningDismissed,
}: {
  addressOrUrl: string
  fromAccountAddress: string | undefined
  coinType: BraveWallet.CoinType | undefined
  token: BraveWallet.BlockchainToken | undefined
  ethAddressChecksum: string
  isBase58: boolean
  zcashAddressError: BraveWallet.ZCashAddressError
  polkadotAddressError: BraveWallet.PolkadotValidationStatus
  fullTokenList: BraveWallet.BlockchainToken[]
  isValidExtension: boolean
  isEnsOnUnsupportedNetwork: boolean
  resolvedDomainAddress: string | undefined
  isSearchingForDomain: boolean
  hasNameServiceError: boolean
  showEnsOffchainWarning: boolean
  isOffChainEnsWarningDismissed: boolean
}) {
  // Do nothing if value is an empty string
  if (addressOrUrl === '') {
    return undefined
  }

  if (addressOrUrl.includes('.') && !isSearchingForDomain) {
    return processDomainLookupResponseWarning(
      isValidExtension,
      isEnsOnUnsupportedNetwork,
      resolvedDomainAddress,
      hasNameServiceError,
      showEnsOffchainWarning,
      isOffChainEnsWarningDismissed,
      fromAccountAddress,
    )
  }

  if (
    fromAccountAddress
    && fromAccountAddress.toLowerCase() === addressOrUrl.toLowerCase()
  ) {
    return AddressMessageInfoIds.sameAddressError
  }

  if (findTokenByContractAddress(addressOrUrl, fullTokenList) !== undefined) {
    return AddressMessageInfoIds.contractAddressError
  }

  switch (coinType) {
    case undefined:
      return undefined
    case BraveWallet.CoinType.ETH: {
      return processEthereumAddress(addressOrUrl, token, ethAddressChecksum)
    }
    case BraveWallet.CoinType.FIL: {
      return processFilecoinAddress(addressOrUrl, ethAddressChecksum)
    }
    case BraveWallet.CoinType.SOL: {
      return processSolanaAddress(isBase58)
    }
    case BraveWallet.CoinType.BTC: {
      return processBitcoinAddress(
        addressOrUrl,
        token?.chainId === BraveWallet.BITCOIN_TESTNET,
      )
    }
    case BraveWallet.CoinType.ZEC: {
      return processZCashAddress(zcashAddressError)
    }
    case BraveWallet.CoinType.ADA: {
      return processCardanoAddress(
        addressOrUrl,
        token?.chainId === BraveWallet.CARDANO_TESTNET,
      )
    }
    case BraveWallet.CoinType.DOT: {
      return processPolkadotAddress(polkadotAddressError)
    }
    default: {
      console.log(`Unknown coin ${coinType}`)
      return undefined
    }
  }
}
