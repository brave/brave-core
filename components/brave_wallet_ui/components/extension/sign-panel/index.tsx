// Copyright (c) 2021 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.
import * as React from 'react'
import { skipToken } from '@reduxjs/toolkit/query/react'

// Hooks
import { useAccountOrb } from '../../../common/hooks/use-orb'
import { useDisabledDelay } from '../../../common/hooks/use_disabled_delay'

// Queries
import { useAccountQuery } from '../../../common/slices/api.slice.extra'

// Types
import { BraveWallet, SignDataSteps } from '../../../constants/types'

// Utils
import { getLocale } from '../../../../common/locale'
import { formatSignMessageForDisplay } from '../../../utils/string-utils'
import {
  useGetNetworkQuery,
  useProcessSignMessageRequestMutation,
  useSignMessageHardwareMutation,
} from '../../../common/slices/api.slice'
import { isHardwareAccount } from '../../../utils/account-utils'

// Components
import { NavButton } from '../buttons/nav-button/index'
import { PanelTab } from '../panel-tab/index'
import { CreateSiteOrigin } from '../../shared/create-site-origin/index'
import { SignCowSwapOrder } from './cow_swap_order'
import {
  EthSignTypedData, //
} from './common/eth_sign_typed_data'
import { SignMessageBox } from './common/sign_message_box'
import { SignMessageCharacterWarning } from './common/sign_message_character_warning'

// Styled Components
import {
  StyledWrapper,
  AccountCircle,
  AccountNameText,
  TopRow,
  PanelTitle,
  MessageText,
  SignPanelButtonRow,
  WarningTitleRow,
} from './style'

import {
  QueueStepRow,
  QueueStepButton,
  QueueStepText,
} from '../confirm-transaction-panel/common/style'

import {
  TabRow,
  WarningBox,
  WarningText,
  LearnMoreButton,
  URLText,
  WarningIcon,
} from '../shared-panel-styles'
import { Text } from '../../shared/style'

interface Props {
  signMessageData: BraveWallet.SignMessageRequest[]
  showWarning: boolean
}

// TODO: fix broken article link
// https://github.com/brave/brave-browser/issues/39708
const onClickLearnMore = () => {
  chrome.tabs.create(
    {
      url: 'https://support.brave.app/hc/en-us/articles/4409513799693',
    },
    () => {
      if (chrome.runtime.lastError) {
        console.error('tabs.create failed: ' + chrome.runtime.lastError.message)
      }
    },
  )
}

export const SignPanel = (props: Props) => {
  const { signMessageData, showWarning } = props

  // queries
  const { data: network } = useGetNetworkQuery(
    signMessageData[0]
      ? {
          chainId: signMessageData[0].chainId,
          coin: signMessageData[0].coin,
        }
      : skipToken,
  )

  // mutations
  const [processSignMessageRequest] = useProcessSignMessageRequestMutation()
  const [signMessageHardware] = useSignMessageHardwareMutation()

  // state
  const [signStep, setSignStep] = React.useState<SignDataSteps>(
    SignDataSteps.SignData,
  )
  const [selectedQueueData, setSelectedQueueData] =
    React.useState<BraveWallet.SignMessageRequest>(signMessageData[0])
  const [showFormatted, setShowFormatted] = React.useState(true)

  const { account } = useAccountQuery(selectedQueueData?.accountId)
  const ethStandardSignData = selectedQueueData.signData.ethStandardSignData
  const ethSignTypedData = selectedQueueData.signData.ethSignTypedData
  const solanaSignTypedData = selectedQueueData.signData.solanaSignData
  const cardanoSignTypedData = selectedQueueData.signData.cardanoSignData

  // methods
  const onCancel = async () => {
    await processSignMessageRequest({
      approved: false,
      id: signMessageData[0].id,
    }).unwrap()
  }

  // custom hooks
  const orb = useAccountOrb(account)

  // memos
  const signMessageQueueInfo = React.useMemo(() => {
    return {
      queueLength: signMessageData.length,
      queueNumber:
        signMessageData.findIndex((data) => data.id === selectedQueueData.id)
        + 1,
    }
  }, [signMessageData, selectedQueueData])

  const isDisabled = React.useMemo(
    (): boolean =>
      signMessageData.findIndex((data) => data.id === selectedQueueData.id)
      !== 0,
    [signMessageData, selectedQueueData],
  )
  // onSign approves the head of the queue, so a new head restarts the delay
  // even when another queued message is on screen.
  const isConfirmDelayed = useDisabledDelay(signMessageData[0]?.id)

  // methods
  const onContinueSigning = () => {
    setSignStep(SignDataSteps.SignData)
  }

  const onQueueNextSignMessage = () => {
    // Each queued message starts on the formatted view when one is needed.
    setShowFormatted(true)
    if (signMessageQueueInfo.queueNumber === signMessageQueueInfo.queueLength) {
      setSelectedQueueData(signMessageData[0])
      return
    }
    setSelectedQueueData(signMessageData[signMessageQueueInfo.queueNumber])
  }

  const onSign = async () => {
    if (isConfirmDelayed || !account) {
      return
    }

    if (isHardwareAccount(account.accountId)) {
      await signMessageHardware({
        account,
        request: signMessageData[0],
      }).unwrap()
    } else {
      await processSignMessageRequest({
        approved: true,
        id: signMessageData[0].id,
      }).unwrap()
    }
  }

  // effects
  React.useEffect(() => {
    setSelectedQueueData(signMessageData[0])
    setShowFormatted(true)
  }, [signMessageData])

  React.useEffect(() => {
    if (
      showWarning
      || ethSignTypedData
      || (cardanoSignTypedData && network?.coin === BraveWallet.CoinType.ADA)
    ) {
      setSignStep(SignDataSteps.SignRisk)
    }
  }, [showWarning, ethSignTypedData, cardanoSignTypedData, network])

  if (selectedQueueData.signData.ethSignTypedData?.meta?.cowSwapOrder) {
    return (
      <SignCowSwapOrder
        data={selectedQueueData}
        onQueueNextSignMessage={onQueueNextSignMessage}
        queueNumber={signMessageQueueInfo.queueNumber}
        queueLength={signMessageQueueInfo.queueLength}
        onCancel={onCancel}
        onSignIn={onSign}
        isDisabled={isDisabled}
        isSignDelayed={isConfirmDelayed}
      />
    )
  }

  // render
  return (
    <StyledWrapper>
      <TopRow>
        <Text
          textColor='tertiary'
          variant='small.regular'
        >
          {network?.chainName ?? ''}
        </Text>
        {signMessageQueueInfo.queueLength > 1 && (
          <QueueStepRow>
            <QueueStepText
              textColor='secondary'
              variant='default.semibold'
            >
              {signMessageQueueInfo.queueNumber}{' '}
              {getLocale(S.BRAVE_WALLET_QUEUE_OF)}{' '}
              {signMessageQueueInfo.queueLength}
            </QueueStepText>
            <QueueStepButton onClick={onQueueNextSignMessage}>
              {signMessageQueueInfo.queueNumber
              === signMessageQueueInfo.queueLength
                ? getLocale(S.BRAVE_WALLET_QUEUE_FIRST)
                : getLocale(S.BRAVE_WALLET_QUEUE_NEXT)}
            </QueueStepButton>
          </QueueStepRow>
        )}
      </TopRow>
      <AccountCircle orb={orb} />
      <URLText
        textColor='secondary'
        variant='xSmall.regular'
      >
        <CreateSiteOrigin originInfo={selectedQueueData.dappOriginInfo} />
      </URLText>
      <AccountNameText
        textColor='secondary'
        variant='default.semibold'
      >
        {account?.name ?? ''}
      </AccountNameText>
      <PanelTitle
        textColor='primary'
        variant='large.semibold'
      >
        {getLocale(S.BRAVE_WALLET_SIGN_TRANSACTION_TITLE)}
      </PanelTitle>
      {signStep === SignDataSteps.SignRisk && (
        <WarningBox warningType='danger'>
          <WarningTitleRow>
            <WarningIcon />
            <Text
              textColor='error'
              variant='small.semibold'
            >
              {getLocale(S.BRAVE_WALLET_SIGN_WARNING_TITLE)}
            </Text>
          </WarningTitleRow>
          <WarningText
            textColor='error'
            variant='small.regular'
          >
            {getLocale(S.BRAVE_WALLET_SIGN_WARNING)}
          </WarningText>
          <LearnMoreButton onClick={onClickLearnMore}>
            {getLocale(S.BRAVE_WALLET_ALLOW_ADD_NETWORK_LEARN_MORE_BUTTON)}
          </LearnMoreButton>
        </WarningBox>
      )}
      {signStep === SignDataSteps.SignData && (
        <>
          <TabRow>
            <PanelTab
              isSelected={true}
              width='100%'
              text={
                ethSignTypedData
                  ? getLocale(S.BRAVE_WALLET_DETAILS)
                  : getLocale(S.BRAVE_WALLET_SIGN_TRANSACTION_MESSAGE_TITLE)
              }
            />
          </TabRow>

          <SignMessageCharacterWarning
            messages={[
              ethStandardSignData?.message,
              solanaSignTypedData?.message,
              cardanoSignTypedData?.message,
            ]}
            showFormatted={showFormatted}
            onToggle={() => setShowFormatted((current) => !current)}
          />

          <EthSignTypedData
            data={ethSignTypedData}
            width='90%'
          />

          {ethStandardSignData && (
            <SignMessageBox width='90%'>
              <MessageText
                textColor='secondary'
                variant='small.regular'
              >
                {formatSignMessageForDisplay(
                  ethStandardSignData.message,
                  showFormatted,
                )}
              </MessageText>
            </SignMessageBox>
          )}

          {solanaSignTypedData && (
            <SignMessageBox width='90%'>
              <MessageText
                textColor='secondary'
                variant='small.regular'
              >
                {formatSignMessageForDisplay(
                  solanaSignTypedData.message,
                  showFormatted,
                )}
              </MessageText>
            </SignMessageBox>
          )}

          {cardanoSignTypedData && (
            <SignMessageBox width='90%'>
              <MessageText
                textColor='secondary'
                variant='small.regular'
              >
                {formatSignMessageForDisplay(
                  cardanoSignTypedData.message,
                  showFormatted,
                )}
              </MessageText>
            </SignMessageBox>
          )}
        </>
      )}

      <SignPanelButtonRow>
        <NavButton
          buttonType='secondary'
          text={getLocale(S.BRAVE_WALLET_BUTTON_CANCEL)}
          onSubmit={onCancel}
          disabled={isDisabled}
        />
        <NavButton
          buttonType={signStep === SignDataSteps.SignData ? 'sign' : 'danger'}
          text={
            signStep === SignDataSteps.SignData
              ? getLocale(S.BRAVE_WALLET_SIGN_TRANSACTION_BUTTON)
              : getLocale(S.BRAVE_WALLET_BUTTON_CONTINUE)
          }
          onSubmit={() => {
            if (isConfirmDelayed) {
              return
            }
            if (signStep === SignDataSteps.SignRisk) {
              onContinueSigning()
              return
            }
            void onSign()
          }}
          disabled={isDisabled || isConfirmDelayed}
        />
      </SignPanelButtonRow>
    </StyledWrapper>
  )
}

export default SignPanel
