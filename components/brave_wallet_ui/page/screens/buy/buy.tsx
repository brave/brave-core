// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Icon from '@brave/nala/react/icon'
import useMediaQuery from '$web-common/useMediaQuery'

// Types
import { WalletRoutes } from '../../../constants/types'

// Hooks
import { useBuy } from './hooks/use_buy'

// Utils
import { getLocale } from '../../../../common/locale'
import { isComponentInStorybook } from '../../../utils/string-utils'

// Selectors
import { useSafeUISelector } from '../../../common/hooks/use-safe-selector'
import { UISelectors } from '../../../common/selectors'

// Components
import {
  WalletPageWrapper, //
} from '$wallet/page/components/wallet_page_wrapper/wallet_page_wrapper'
import {
  PageTitleHeader, //
} from '$wallet/page/components/card_headers/page_title_header'
import {
  PanelActionHeader, //
} from '$wallet/page/components/card_headers/panel_action_header'
import {
  DefaultPanelHeader, //
} from '$wallet/page/components/card_headers/default_panel_header'
import {
  SelectAssetButton, //
} from './components/select_asset_button/select_asset_button'
import {
  SelectAccountButton, //
} from './components/select_account_button/select_account_button'
import { AmountButton } from './components/amount_button/amount_button'
import { SelectCurrency } from './components/select_currency/select_currency'
import { SelectAccount } from './components/select_account/select_account'
import { SelectAsset } from './components/select_asset/select_asset'
import { BuyQuote } from './components/buy_quote/buy_quote'
import { CreateAccount } from './components/create_account/create_account'

// Styled Components
import {
  ContentWrapper,
  ControlPanel,
  Divider,
  Loader,
  LoaderText,
  ServiceProvidersWrapper,
  PaymentMethodIcon,
  SearchAndFilterRow,
  SearchBarWrapper,
  DropdownRow,
  Dropdown,
  InfoIconWrapper,
  InfoIcon,
} from './buy.style'
import { Column, Row, Text } from '../../../components/shared/style'
import { SearchInput } from './components/shared/style'

export const Buy = () => {
  // State
  const [isCurrencyDialogOpen, setIsCurrencyDialogOpen] = React.useState(false)
  const [isAssetDialogOpen, setIsAssetDialogOpen] = React.useState(false)
  const [isAccountDialogOpen, setIsAccountDialogOpen] = React.useState(false)

  // Hooks
  const {
    selectedMeldAsset,
    selectedCurrency,
    selectedAccount,
    amount,
    isLoadingAssets,
    formattedCryptoEstimate,
    fiatCurrencies,
    accounts,
    cryptoCurrencies,
    defaultFiatCurrency,
    isFetchingQuotes,
    quotes,
    filteredQuotes,
    onSelectToken,
    onSelectAccount,
    onSelectCurrency,
    onSetAmount,
    serviceProviders,
    selectedCountryCode,
    isLoadingPaymentMethods,
    isLoadingCountries,
    countries,
    paymentMethods,
    selectedPaymentMethod,
    onSelectPaymentMethod,
    onSelectCountry,
    isCreatingWidgetFor,
    onBuy,
    searchTerm,
    onSearch,
    hasQuoteError,
    showCreateAccount,
    onCloseCreateAccount,
    pendingSelectedToken,
    amountError,
  } = useBuy()

  // Redux
  const isPanel = useSafeUISelector(UISelectors.isPanel)
  const isMobile = useSafeUISelector(UISelectors.isMobile)
  const isSidePanel = useSafeUISelector(UISelectors.isSidePanel)
  const isMobileOrPanel = isMobile || isPanel

  // Computed
  const selectedCountry = countries?.find(
    (country) =>
      country.countryCode.toLowerCase() === selectedCountryCode.toLowerCase(),
  )
  const isDarkMode = useMediaQuery('(prefers-color-scheme: dark)')
  const isStorybook = isComponentInStorybook()
  const pageTitle = getLocale(S.BRAVE_WALLET_BUY_ASSET).replace(
    '$1',
    selectedMeldAsset.symbol,
  )
  const isFetchingFirstTimeQuotes = isFetchingQuotes && quotes?.length === 0

  return (
    <>
      <WalletPageWrapper
        wrapContentInBox={true}
        useCardInPanel={true}
        hideNav={!isSidePanel && isMobileOrPanel}
        hideHeader={isMobileOrPanel}
        cardHeader={
          isSidePanel ? (
            <DefaultPanelHeader
              expandRoute={WalletRoutes.BuyPageStart}
              title={pageTitle}
            />
          ) : isMobileOrPanel ? (
            <PanelActionHeader
              title={pageTitle}
              expandRoute={WalletRoutes.BuyPageStart}
            />
          ) : (
            <PageTitleHeader title={pageTitle} />
          )
        }
        useDarkBackground={isMobileOrPanel}
        noPadding={isMobileOrPanel}
        noCardPadding={isMobileOrPanel}
      >
        <ContentWrapper
          width='100%'
          height='100%'
          justifyContent='flex-start'
          isSidePanel={isSidePanel}
        >
          <ControlPanel
            width='100%'
            isSidePanel={isSidePanel}
          >
            <SelectAssetButton
              labelText={getLocale(S.BRAVE_WALLET_ASSETS)}
              selectedAsset={selectedMeldAsset}
              onClick={() => setIsAssetDialogOpen(true)}
            />
            <SelectAccountButton
              labelText={getLocale(S.BRAVE_WALLET_SUBVIEW_ACCOUNT)}
              selectedAccount={selectedAccount}
              onClick={() => setIsAccountDialogOpen(true)}
            />
            <AmountButton
              labelText={getLocale(S.BRAVE_WALLET_SWAP_FROM)}
              currencyCode={
                selectedCurrency?.currencyCode || defaultFiatCurrency
              }
              amount={amount}
              onClick={() => {
                setIsCurrencyDialogOpen(true)
              }}
              onChange={onSetAmount}
              estimatedCryptoAmount={formattedCryptoEstimate}
              amountError={amountError}
            />
          </ControlPanel>
          <ServiceProvidersWrapper
            fullWidth={true}
            justifyContent='flex-start'
            isSidePanel={isSidePanel}
          >
            <Divider isSidePanel={isSidePanel} />
            <SearchAndFilterRow
              width='100%'
              justifyContent='space-between'
              alignItems='flex-end'
              isSidePanel={isSidePanel}
            >
              <SearchBarWrapper
                width='100%'
                isSidePanel={isSidePanel}
              >
                <SearchInput
                  placeholder={getLocale(S.BRAVE_WALLET_SEARCH_TEXT)}
                  value={searchTerm}
                  onInput={(e) => onSearch(e.value)}
                  size='small'
                  disabled={isFetchingFirstTimeQuotes}
                >
                  <Icon
                    name='search'
                    slot='left-icon'
                  />
                </SearchInput>
              </SearchBarWrapper>
              <DropdownRow isSidePanel={isSidePanel}>
                <Dropdown
                  value={selectedCountryCode}
                  onChange={(detail) => onSelectCountry(detail.value!)}
                  disabled={isFetchingFirstTimeQuotes || isLoadingCountries}
                  isSidePanel={isSidePanel}
                >
                  <div slot='value'>{selectedCountry?.name}</div>
                  {countries?.map((country) => {
                    return (
                      <leo-option
                        key={country.countryCode}
                        value={country.countryCode}
                      >
                        {country.name}
                      </leo-option>
                    )
                  })}
                </Dropdown>
                <Dropdown
                  value={selectedPaymentMethod.paymentMethod}
                  onChange={(detail) => onSelectPaymentMethod(detail.value!)}
                  disabled={
                    isFetchingFirstTimeQuotes || isLoadingPaymentMethods
                  }
                  isSidePanel={isSidePanel}
                >
                  <div slot='value'>{selectedPaymentMethod.name}</div>
                  {paymentMethods?.map((paymentMethod) => {
                    const logoUrl = isDarkMode
                      ? paymentMethod.darkUrl
                      : paymentMethod.lightUrl
                    return (
                      <leo-option
                        key={paymentMethod.paymentMethod}
                        value={paymentMethod.paymentMethod}
                      >
                        <Row
                          width='unset'
                          justifyContent='flex-start'
                        >
                          <PaymentMethodIcon
                            src={
                              isStorybook
                                ? (logoUrl ?? '')
                                : `chrome://image?url=${encodeURIComponent(
                                    logoUrl ?? '',
                                  )}&staticEncode=true`
                            }
                          />
                          {paymentMethod.name}
                        </Row>
                      </leo-option>
                    )
                  })}
                </Dropdown>
              </DropdownRow>
            </SearchAndFilterRow>
            {isFetchingFirstTimeQuotes ? (
              <Column
                fullWidth={true}
                height='300px'
              >
                <Loader />
                <LoaderText>
                  {getLocale(S.BRAVE_WALLET_GETTING_BEST_PRICES)}
                </LoaderText>
              </Column>
            ) : (
              <>
                {hasQuoteError ? (
                  <Column
                    fullWidth={true}
                    height='300px'
                    gap='8px'
                  >
                    <InfoIconWrapper>
                      <InfoIcon />
                    </InfoIconWrapper>
                    <Text
                      textSize='16px'
                      textColor='primary'
                      isBold={true}
                    >
                      {getLocale(S.BRAVE_WALLET_NO_PROVIDER_FOUND).replace(
                        '$1',
                        selectedMeldAsset.symbol,
                      )}
                    </Text>
                    <Text
                      textSize='14px'
                      textColor='secondary'
                      isBold={false}
                    >
                      {getLocale(
                        S.BRAVE_WALLET_TRY_SEARCHING_FOR_DIFFERENT_ASSET,
                      )}
                    </Text>
                  </Column>
                ) : (
                  <>
                    {searchTerm !== '' && filteredQuotes.length === 0 ? (
                      <Column
                        fullWidth={true}
                        height='300px'
                        gap='8px'
                      >
                        <InfoIconWrapper>
                          <InfoIcon />
                        </InfoIconWrapper>
                        <Text
                          textSize='16px'
                          textColor='primary'
                          isBold={true}
                        >
                          {getLocale(S.BRAVE_WALLET_NO_RESULTS_FOUND).replace(
                            '$1',
                            searchTerm,
                          )}
                        </Text>
                        <Text
                          textSize='14px'
                          textColor='secondary'
                          isBold={false}
                        >
                          {getLocale(S.BRAVE_WALLET_TRY_DIFFERENT_KEYWORDS)}
                        </Text>
                      </Column>
                    ) : (
                      <Column
                        width='100%'
                        gap='16px'
                      >
                        {filteredQuotes?.map((quote, index) => (
                          <BuyQuote
                            key={quote.serviceProvider}
                            quote={quote}
                            serviceProviders={serviceProviders || []}
                            isBestOption={
                              filteredQuotes.length > 1 && index === 0
                            }
                            isOpenOverride={index === 0}
                            isCreatingWidget={
                              isCreatingWidgetFor === quote.serviceProvider
                            }
                            onBuy={onBuy}
                            selectedAsset={selectedMeldAsset}
                          />
                        ))}
                      </Column>
                    )}
                  </>
                )}
              </>
            )}
          </ServiceProvidersWrapper>
        </ContentWrapper>
      </WalletPageWrapper>

      <SelectAsset
        isOpen={isAssetDialogOpen}
        assets={cryptoCurrencies || []}
        selectedAsset={selectedMeldAsset}
        isLoadingAssets={isLoadingAssets}
        onSelectAsset={(asset) => {
          onSelectToken(asset)
          setIsAssetDialogOpen(false)
        }}
        onClose={() => setIsAssetDialogOpen(false)}
      />

      <SelectCurrency
        isOpen={isCurrencyDialogOpen}
        selectedCurrency={selectedCurrency}
        currencies={fiatCurrencies || []}
        onSelectCurrency={(currency) => {
          onSelectCurrency(currency)
          setIsCurrencyDialogOpen(false)
        }}
        onClose={() => setIsCurrencyDialogOpen(false)}
      />

      <SelectAccount
        isOpen={isAccountDialogOpen}
        accounts={accounts}
        onSelect={(account) => {
          onSelectAccount(account)
          setIsAccountDialogOpen(false)
        }}
        selectedAsset={selectedMeldAsset}
        onClose={() => setIsAccountDialogOpen(false)}
      />

      <CreateAccount
        isOpen={showCreateAccount}
        token={pendingSelectedToken || selectedMeldAsset}
        onClose={onCloseCreateAccount}
        onSelectToken={onSelectToken}
      />
    </>
  )
}
