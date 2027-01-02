// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { skipToken } from '@reduxjs/toolkit/query'
import Button from '@brave/nala/react/button'

// types
import { BraveWallet } from '../../../constants/types'

// utils
import { getLocale } from '../../../../common/locale'
import { useDisabledDelay } from '../../../common/hooks/use_disabled_delay'
import {
  useAcknowledgePendingAddChainRequestMutation,
  useAcknowledgeSwitchChainRequestMutation,
  useGetNetworkForAccountOnActiveOriginQuery,
  useGetNetworkQuery,
  useGetSelectedDappAccountsQuery,
} from '../../../common/slices/api.slice'

// Components
import { CreateNetworkIcon } from '../../shared/create-network-icon'
import { BottomSheet } from '../../shared/bottom_sheet/bottom_sheet'
import { NetworkInfo } from '../network_info/network_info'
import { OriginInfoCard } from '../origin_info_card/origin_info_card'

// Styled Components
import {
  StyledWrapper,
  HeaderText,
  Title,
  Description,
  DetailsButton,
  LearnMoreButton,
  NetworkInfoBox,
  NetworkInfoLabel,
  NetworkInfoText,
  DividerWrapper,
  ArrowIconWrapper,
  ArrowIcon,
  Card,
  ButtonRow,
} from './allow_add_change_network_panel.style'
import { Column, Row, VerticalDivider } from '../../shared/style'

export type Props =
  | {
      addChainRequest: BraveWallet.AddChainRequest
      switchChainRequest?: never
    }
  | {
      switchChainRequest: BraveWallet.SwitchChainRequest
      addChainRequest?: never
    }

const onLearnMore = () => {
  chrome.tabs
    .create({
      url:
        'https://support.brave.app'
        + '/hc/en-us/articles/4415497656461-Brave-Wallet-FAQ',
    })
    .catch((e) => {
      console.error(e)
    })
}

export function AllowAddChangeNetworkPanel(props: Props) {
  const { addChainRequest, switchChainRequest } = props

  // state
  const [showNetworkDetails, setShowNetworkDetails] = React.useState(false)

  // computed from props
  const dappOriginInfo = switchChainRequest
    ? switchChainRequest.dappOriginInfo
    : addChainRequest.dappOriginInfo

  // queries
  const { data: dappsAccounts } = useGetSelectedDappAccountsQuery()
  const { data: selectedNetwork } = useGetNetworkForAccountOnActiveOriginQuery({
    accountId: dappsAccounts?.ethAccountId,
    activeOriginSpec: dappOriginInfo.originSpec,
  })

  const { data: switchChainRequestNetwork } = useGetNetworkQuery(
    switchChainRequest
      ? {
          chainId: switchChainRequest.chainId,
          // Passed ETH here since AllowAddChangeNetworkPanel
          // is only used for EVM networks
          // and switchChainRequest doesn't return coinType.
          coin: BraveWallet.CoinType.ETH,
        }
      : skipToken,
  )
  const addChainRequestNetwork = addChainRequest?.networkInfo
  const networkDetails = switchChainRequest
    ? switchChainRequestNetwork
    : addChainRequestNetwork

  // mutations
  const [acknowledgeSwitchChainRequest] =
    useAcknowledgeSwitchChainRequestMutation()

  // mutations
  const [acknowledgePendingAddChainRequest] =
    useAcknowledgePendingAddChainRequestMutation()

  const isConfirmDelayed = useDisabledDelay(
    addChainRequest
      ? addChainRequest.networkInfo.chainId
      : switchChainRequest?.requestId,
  )

  const onApproveAddNetwork = async () => {
    if (isConfirmDelayed || !addChainRequest) {
      return
    }
    await acknowledgePendingAddChainRequest({
      chainId: addChainRequest.networkInfo.chainId,
      isApproved: true,
    }).unwrap()
  }

  const onApproveChangeNetwork = async () => {
    if (isConfirmDelayed || !switchChainRequest) {
      return
    }
    await acknowledgeSwitchChainRequest({
      requestId: switchChainRequest.requestId,
      isApproved: true,
    }).unwrap()
  }

  const onCancelAddNetwork = async () => {
    if (!addChainRequest) {
      return
    }
    await acknowledgePendingAddChainRequest({
      chainId: addChainRequest.networkInfo.chainId,
      isApproved: false,
    }).unwrap()
  }

  const onCancelChangeNetwork = async () => {
    if (!switchChainRequest) {
      return
    }
    await acknowledgeSwitchChainRequest({
      requestId: switchChainRequest.requestId,
      isApproved: false,
    }).unwrap()
  }

  // render
  return (
    <StyledWrapper
      justifyContent='space-between'
      width='100%'
      height='100%'
    >
      <Row padding='18px'>
        <HeaderText textColor='primary'>
          {switchChainRequest
            ? getLocale(S.BRAVE_WALLET_ALLOW_CHANGE_NETWORK_BUTTON)
            : getLocale(S.BRAVE_WALLET_ADD_NETWORK)}
        </HeaderText>
      </Row>
      <VerticalDivider />
      <Column
        padding='8px'
        width='100%'
        height='100%'
      >
        <Card
          width='100%'
          height='100%'
          justifyContent='space-between'
        >
          <OriginInfoCard origin={dappOriginInfo} />
          <Column
            padding='0px 16px'
            gap='8px'
          >
            <Title textColor='primary'>
              {switchChainRequest
                ? getLocale(S.BRAVE_WALLET_ALLOW_CHANGE_NETWORK_TITLE)
                : getLocale(S.BRAVE_WALLET_ALLOW_ADD_NETWORK_TITLE)}
            </Title>
            <Description textColor='tertiary'>
              {switchChainRequest
                ? getLocale(S.BRAVE_WALLET_ALLOW_CHANGE_NETWORK_DESCRIPTION)
                : getLocale(S.BRAVE_WALLET_ALLOW_ADD_NETWORK_DESCRIPTION)}{' '}
              {addChainRequest && (
                <LearnMoreButton onClick={onLearnMore}>
                  {getLocale(
                    S.BRAVE_WALLET_ALLOW_ADD_NETWORK_LEARN_MORE_BUTTON,
                  )}
                </LearnMoreButton>
              )}
            </Description>
          </Column>
          <Column
            padding='0px 10px'
            width='100%'
            gap='16px'
          >
            {switchChainRequest && (
              <NetworkInfoBox
                alignItems='flex-start'
                justifyContent='flex-start'
                padding='16px'
                gap='22px'
                width='100%'
              >
                <Column
                  alignItems='flex-start'
                  justifyContent='flex-start'
                >
                  <NetworkInfoLabel textColor='secondary'>
                    {getLocale(S.BRAVE_WALLET_FROM)}:
                  </NetworkInfoLabel>
                  <Row
                    gap='8px'
                    justifyContent='flex-start'
                  >
                    <CreateNetworkIcon
                      size='huge'
                      network={selectedNetwork}
                    />
                    <Column
                      alignItems='flex-start'
                      justifyContent='flex-start'
                    >
                      <NetworkInfoText
                        textColor='primary'
                        textAlign='left'
                      >
                        {selectedNetwork?.chainName ?? ''}
                      </NetworkInfoText>
                      <NetworkInfoLabel
                        textColor='secondary'
                        textAlign='left'
                      >
                        {selectedNetwork?.rpcEndpoints[
                          selectedNetwork?.activeRpcEndpointIndex
                        ]?.url ?? ''}
                      </NetworkInfoLabel>
                    </Column>
                  </Row>
                </Column>
                <DividerWrapper>
                  <ArrowIconWrapper>
                    <ArrowIcon />
                  </ArrowIconWrapper>
                  <VerticalDivider />
                </DividerWrapper>
                <Column
                  alignItems='flex-start'
                  justifyContent='flex-start'
                  width='100%'
                >
                  <NetworkInfoLabel textColor='secondary'>
                    {getLocale(S.BRAVE_WALLET_SWAP_TO)}:
                  </NetworkInfoLabel>
                  <Row
                    gap='8px'
                    justifyContent='flex-start'
                  >
                    <CreateNetworkIcon
                      size='huge'
                      network={switchChainRequestNetwork}
                    />
                    <Column
                      alignItems='flex-start'
                      justifyContent='flex-start'
                      width='100%'
                    >
                      <Row
                        justifyContent='space-between'
                        alignItems='center'
                      >
                        <NetworkInfoText
                          textColor='primary'
                          textAlign='left'
                        >
                          {switchChainRequestNetwork?.chainName ?? ''}
                        </NetworkInfoText>
                        <DetailsButton
                          onClick={() => setShowNetworkDetails(true)}
                        >
                          {getLocale(S.BRAVE_WALLET_DETAILS)}
                        </DetailsButton>
                      </Row>
                      <NetworkInfoLabel
                        textColor='secondary'
                        textAlign='left'
                      >
                        {switchChainRequestNetwork?.rpcEndpoints[
                          switchChainRequestNetwork?.activeRpcEndpointIndex
                        ]?.url || ''}
                      </NetworkInfoLabel>
                    </Column>
                  </Row>
                </Column>
              </NetworkInfoBox>
            )}
            {addChainRequest && (
              <NetworkInfoBox
                alignItems='flex-start'
                justifyContent='flex-start'
                padding='16px'
                gap='16px'
                width='100%'
              >
                <Column
                  alignItems='flex-start'
                  justifyContent='flex-start'
                >
                  <NetworkInfoLabel textColor='secondary'>
                    {getLocale(S.BRAVE_WALLET_ALLOW_ADD_NETWORK_NAME)}
                  </NetworkInfoLabel>
                  <NetworkInfoText textColor='primary'>
                    {addChainRequestNetwork?.chainName ?? ''}
                  </NetworkInfoText>
                </Column>
                <VerticalDivider />
                <Column
                  alignItems='flex-start'
                  justifyContent='flex-start'
                >
                  <NetworkInfoLabel textColor='secondary'>
                    {getLocale(S.BRAVE_WALLET_ALLOW_ADD_NETWORK_URL)}
                  </NetworkInfoLabel>
                  <NetworkInfoText textColor='primary'>
                    {addChainRequestNetwork?.rpcEndpoints[
                      addChainRequestNetwork?.activeRpcEndpointIndex
                    ]?.url || ''}
                  </NetworkInfoText>
                </Column>
              </NetworkInfoBox>
            )}
            {addChainRequest && (
              <Button
                kind='plain'
                size='medium'
                onClick={() => setShowNetworkDetails(true)}
              >
                {getLocale(S.BRAVE_WALLET_ALLOW_ADD_NETWORK_DETAILS_BUTTON)}
              </Button>
            )}
          </Column>
          <ButtonRow>
            <Button
              kind='outline'
              size='medium'
              onClick={
                addChainRequest ? onCancelAddNetwork : onCancelChangeNetwork
              }
            >
              {getLocale(S.BRAVE_WALLET_BUTTON_CANCEL)}
            </Button>
            <Button
              kind='filled'
              size='medium'
              disabled={isConfirmDelayed}
              isDisabled={isConfirmDelayed}
              onClick={
                addChainRequest ? onApproveAddNetwork : onApproveChangeNetwork
              }
            >
              {switchChainRequest
                ? getLocale(S.BRAVE_WALLET_ALLOW_CHANGE_NETWORK_BUTTON)
                : getLocale(S.BRAVE_WALLET_ALLOW_ADD_NETWORK_BUTTON)}
            </Button>
          </ButtonRow>
        </Card>
      </Column>
      <BottomSheet
        isOpen={showNetworkDetails}
        onClose={() => setShowNetworkDetails(false)}
        title={networkDetails?.chainName ?? ''}
      >
        {networkDetails && (
          <Column
            padding='24px 16px 16px 16px'
            width='100%'
          >
            <NetworkInfo network={networkDetails} />
          </Column>
        )}
      </BottomSheet>
    </StyledWrapper>
  )
}

export default AllowAddChangeNetworkPanel
