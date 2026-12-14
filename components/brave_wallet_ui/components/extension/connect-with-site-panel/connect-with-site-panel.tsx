// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { skipToken } from '@reduxjs/toolkit/query/react'

// Types
import {
  WalletRoutes,
  BraveWallet,
  DAppConnectedPermissionsOption,
} from '$wallet/constants/types'

// Options
import {
  DAppPermittedOptions,
  DAppNotPermittedOptions,
} from '$wallet/options/dapp-connected-permissions'

// Components
import { ConnectWithSiteHeader } from './connect-with-site-header/connect-with-site-header'
import { SelectAccountItem } from './select-account-item/select-account-item'
import { PermissionDurationDropdown } from './permission-duration-dropdown/permission-duration-dropdown'

// Styled Components
import {
  StyledWrapper,
  ScrollContainer,
  BackgroundContainer,
  SelectAddressContainer,
  ButtonRow,
  PermissionsWrapper,
  PermissionsContainer,
  SectionLabel,
  SectionPoint,
  BulletContainer,
  BulletIcon,
  AddAccountText,
  AddAccountIcon,
  IconCircle,
  WhiteSpace,
  NavButton,
  DurationLabel,
} from './connect-with-site-panel.style'
import { ConnectPanelButton } from './select-account-item/select-account-item.style'
import {
  Row,
  HorizontalSpace,
  VerticalSpace,
  VerticalDivider,
  Text,
} from '$wallet/components/shared/style'

// Utils
import { getLocale } from '$web-common/locale'

// Queries
import { useAccountsQuery } from '$wallet/common/slices/api.slice.extra'

// Hooks
import { useBalancesFetcher } from '$wallet/common/hooks/use-balances-fetcher'
import { useDisabledDelay } from '$wallet/common/hooks/use_disabled_delay'
import {
  useCancelConnectToSiteMutation,
  useConnectToSiteMutation,
  useGetIsPrivateWindowQuery,
  useGetVisibleNetworksQuery,
} from '$wallet/common/slices/api.slice'

const onClickAddAccount = () => {
  chrome.tabs.create(
    { url: `chrome://wallet${WalletRoutes.AddAccountModal}` },
    () => {
      if (chrome.runtime.lastError) {
        console.error('tabs.create failed: ' + chrome.runtime.lastError.message)
      }
    },
  )
}

interface Props {
  originInfo: BraveWallet.OriginInfo
  accountIdsToConnect: BraveWallet.AccountId[]
}

export const ConnectWithSite = (props: Props) => {
  const { originInfo, accountIdsToConnect } = props

  // State
  const [accountToConnect, setAccountToConnect] =
    React.useState<BraveWallet.AccountInfo>()
  const [selectedDuration, setSelectedDuration] =
    React.useState<BraveWallet.PermissionLifetimeOption>(
      BraveWallet.PermissionLifetimeOption.kPageClosed,
    )
  const [isReadyToConnect, setIsReadyToConnect] = React.useState<boolean>(false)
  const [isScrolled, setIsScrolled] = React.useState<boolean>(false)

  // Refs
  let scrollRef = React.useRef<HTMLDivElement | null>(null)

  // Queries
  const { data: isPrivateWindow } = useGetIsPrivateWindowQuery()
  const { accounts } = useAccountsQuery()

  // Memos
  const accountsToConnect = React.useMemo(
    () =>
      accounts.filter((account) =>
        accountIdsToConnect.some(
          (accountId) => accountId.uniqueKey === account.accountId.uniqueKey,
        ),
      ),
    [accounts, accountIdsToConnect],
  )

  // Mutations
  const [connectToSite] = useConnectToSiteMutation()
  const [cancelConnectToSite] = useCancelConnectToSiteMutation()
  const isConfirmDelayed = useDisabledDelay(originInfo.originSpec)

  // Methods
  const onNext = React.useCallback(async () => {
    if (isConfirmDelayed) {
      return
    }
    if (!isReadyToConnect) {
      setIsReadyToConnect(true)
      return
    }
    if (accountToConnect) {
      await connectToSite({
        accountIdToConnect: accountToConnect.accountId,
        duration: selectedDuration,
      })
    }
  }, [
    isConfirmDelayed,
    connectToSite,
    isReadyToConnect,
    accountToConnect,
    selectedDuration,
  ])

  const onCancel = React.useCallback(async () => {
    await cancelConnectToSite()
  }, [cancelConnectToSite])

  const onSelectAccount = React.useCallback(
    (account: BraveWallet.AccountInfo) => () => {
      setAccountToConnect(
        accountToConnect?.accountId.uniqueKey === account.accountId.uniqueKey
          ? undefined
          : account,
      )
    },
    [accountToConnect],
  )

  const onScroll = () => {
    const scrollPosition = scrollRef.current
    if (scrollPosition !== null) {
      const { scrollTop } = scrollPosition
      if (scrollTop > 40) {
        setIsScrolled(true)
      } else {
        setIsScrolled(false)
      }
    }
  }

  const { data: networkList = [] } = useGetVisibleNetworksQuery()

  const { data: tokenBalancesRegistry } = useBalancesFetcher(
    accountsToConnect && networkList
      ? {
          accounts: accountsToConnect,
          networks: networkList,
        }
      : skipToken,
  )

  return (
    <StyledWrapper>
      <BackgroundContainer
        backgroundImage={`chrome://favicon2?size=64&pageUrl=${encodeURIComponent(
          originInfo.originSpec,
        )}`}
      />

      <ConnectWithSiteHeader
        isScrolled={isScrolled}
        isReadyToConnect={isReadyToConnect}
        address={
          accountToConnect?.address || accountToConnect?.accountId.uniqueKey
        }
        onBack={() => setIsReadyToConnect(false)}
        originInfo={originInfo}
      />

      <ScrollContainer
        ref={scrollRef}
        onScroll={onScroll}
      >
        {!isReadyToConnect && (
          <>
            <SelectAddressContainer>
              <ConnectPanelButton
                border='bottom'
                onClick={onClickAddAccount}
              >
                <Row
                  padding='8px 0px'
                  justifyContent='space-between'
                >
                  <Row justifyContent='flex-start'>
                    <IconCircle>
                      <AddAccountIcon name='plus-add' />
                    </IconCircle>
                    <AddAccountText variant='default.semibold'>
                      {getLocale(S.BRAVE_WALLET_ADD_ACCOUNT)}
                    </AddAccountText>
                  </Row>
                  <AddAccountIcon name='arrow-right' />
                </Row>
              </ConnectPanelButton>
              <Row
                padding='8px 0px'
                justifyContent='flex-start'
              >
                <Text
                  variant='default.semibold'
                  textColor='primary'
                >
                  {getLocale(S.BRAVE_WALLET_CONNECT_WITH_SITE)}
                </Text>
              </Row>
              {accountsToConnect.map((account) => (
                <SelectAccountItem
                  key={account.accountId.uniqueKey}
                  onSelectAccount={onSelectAccount(account)}
                  account={account}
                  isSelected={
                    accountToConnect?.accountId.uniqueKey
                    === account.accountId.uniqueKey
                  }
                  tokenBalancesRegistry={tokenBalancesRegistry}
                />
              ))}
            </SelectAddressContainer>
            <WhiteSpace />
          </>
        )}

        {isReadyToConnect && (
          <PermissionsWrapper
            fullHeight={false}
            fullWidth={true}
            padding='0px 16px 20px 16px'
          >
            <PermissionsContainer
              fullHeight={true}
              fullWidth={true}
              justifyContent='flex-start'
              alignItems='flex-start'
              padding='8px 16px 16px 16px'
            >
              <SectionLabel
                textColor='primary'
                variant='small.semibold'
                textAlign='left'
              >
                {getLocale(S.BRAVE_WALLET_PERMISSION_DURATION)}
              </SectionLabel>
              {isPrivateWindow ? (
                <DurationLabel>
                  {getLocale(S.BRAVE_WALLET_PERMISSION_UNTIL_CLOSE)}
                </DurationLabel>
              ) : (
                <PermissionDurationDropdown
                  selectedDuration={selectedDuration}
                  setSelectedDuration={setSelectedDuration}
                />
              )}
              <VerticalDivider />
              <VerticalSpace space='8px' />
              <SectionLabel
                textColor='primary'
                variant='small.semibold'
                textAlign='left'
              >
                {getLocale(S.BRAVE_WALLET_CONNECT_PERMITTED_LABEL)}
              </SectionLabel>
              {DAppPermittedOptions.map(
                (option: DAppConnectedPermissionsOption, index) => (
                  <Row
                    key={option.name}
                    marginBottom={
                      DAppPermittedOptions.length < 2
                        ? 0
                        : index === DAppPermittedOptions.length - 1
                          ? 16
                          : 8
                    }
                    justifyContent='flex-start'
                  >
                    <BulletContainer status='success'>
                      <BulletIcon
                        status='success'
                        name='check-normal'
                      />
                    </BulletContainer>
                    <SectionPoint
                      textColor='primary'
                      variant='small.regular'
                      textAlign='left'
                    >
                      {getLocale(option.name)}
                    </SectionPoint>
                  </Row>
                ),
              )}
              <SectionLabel
                textColor='primary'
                variant='small.semibold'
                textAlign='left'
              >
                {getLocale(S.BRAVE_WALLET_CONNECT_NOT_PERMITTED_LABEL)}
              </SectionLabel>
              {DAppNotPermittedOptions.map(
                (option: DAppConnectedPermissionsOption, index) => (
                  <Row
                    key={option.name}
                    marginBottom={
                      DAppNotPermittedOptions.length < 2
                        ? 0
                        : index === DAppPermittedOptions.length - 1
                          ? 16
                          : 8
                    }
                    justifyContent='flex-start'
                  >
                    <BulletContainer status='error'>
                      <BulletIcon
                        status='error'
                        name='close'
                      />
                    </BulletContainer>
                    <SectionPoint
                      textColor='primary'
                      variant='small.regular'
                      textAlign='left'
                    >
                      {getLocale(option.name)}
                    </SectionPoint>
                  </Row>
                ),
              )}
            </PermissionsContainer>
          </PermissionsWrapper>
        )}
      </ScrollContainer>
      <ButtonRow
        padding={16}
        isReadyToConnect={isReadyToConnect}
      >
        <NavButton
          size='large'
          kind='outline'
          onClick={onCancel}
        >
          {getLocale(S.BRAVE_WALLET_BUTTON_CANCEL)}
        </NavButton>
        <HorizontalSpace space='16px' />
        <NavButton
          size='large'
          kind='filled'
          isDisabled={!accountToConnect || isConfirmDelayed}
          onClick={onNext}
        >
          {isReadyToConnect
            ? getLocale(S.BRAVE_WALLET_ADD_ACCOUNT_CONNECT)
            : getLocale(S.BRAVE_WALLET_CONNECT_WITH_SITE_NEXT)}
        </NavButton>
      </ButtonRow>
    </StyledWrapper>
  )
}

export default ConnectWithSite
