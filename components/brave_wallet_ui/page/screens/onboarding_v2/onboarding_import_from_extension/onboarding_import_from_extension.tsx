// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { useHistory } from 'react-router'

// Utils
import { getLocale } from '$web-common/locale'
import {
  useCheckExternalWalletPasswordMutation,
  useGetWalletsToImportQuery,
  useImportFromMetaMaskMutation,
} from '$wallet/common/slices/api.slice'

// Types
import { BraveWallet, WalletRoutes } from '$wallet/constants/types'

// Components
import {
  LoadingSkeleton, //
} from '$wallet/components/shared/loading-skeleton/index'
import {
  PasswordInput, //
} from '$wallet/components/shared/password-input/password-input-v2'
import {
  NewPasswordInput,
  NewPasswordValues,
} from '$wallet/components/shared/password-input/new-password-input'
import {
  OnboardingCreatingWallet, //
} from '../onboarding_creating_wallet/onboarding_creating_wallet'
import {
  OnboardingContentLayout, //
} from '../components/onboarding_content_layout/onboarding_content_layout'

// Styled Components
import { ErrorText, Row, Column, Text } from '$wallet/components/shared/style'
import { Button } from '../onboarding.style'
import { SecondaryButton } from './onboarding_import_from_extension.style'

type RestoreFromExtensionSteps = 'newPassword' | 'currentPassword'

export const OnboardingImportFromExtension = () => {
  // Hooks
  const history = useHistory()

  // Queries
  const { isFetching: isCheckingExtensions } = useGetWalletsToImportQuery()

  // Mutations
  const [checkExtensionPassword, { isLoading: isCheckingImportPassword }] =
    useCheckExternalWalletPasswordMutation()

  const [
    importFromMetaMask,
    {
      data: importFromMetaMaskResult,
      isLoading: isImportingFromMetaMaskExtension,
    },
  ] = useImportFromMetaMaskMutation()

  // Computed
  const isCreatingWallet = isImportingFromMetaMaskExtension

  // State
  const [isPasswordValid, setIsPasswordValid] = React.useState(false)
  const [password, setPassword] = React.useState('')
  const [extensionPassword, setExtensionPassword] = React.useState('')
  const [extensionPasswordError, setExtensionPasswordError] = React.useState('')
  const [currentStep, setCurrentStep] =
    React.useState<RestoreFromExtensionSteps>('currentPassword')

  const importWalletError =
    extensionPasswordError || importFromMetaMaskResult?.errorMessage

  // Methods
  const checkImportPassword = React.useCallback(async () => {
    const results = await checkExtensionPassword({
      walletType: BraveWallet.ExternalWalletType.MetaMask,
      password: extensionPassword,
    }).unwrap()
    if (results.errorMessage) {
      setExtensionPasswordError(results.errorMessage)
    } else {
      setExtensionPasswordError('')
      setCurrentStep('newPassword')
    }
  }, [checkExtensionPassword, extensionPassword])

  const importWallet = React.useCallback(async () => {
    if (!isPasswordValid) {
      return
    }

    const result = await importFromMetaMask({
      password: extensionPassword,
      newPassword: password,
    }).unwrap()
    if (!result.success) {
      return
    }
    history.push(WalletRoutes.OnboardingComplete)
  }, [
    isPasswordValid,
    importFromMetaMask,
    extensionPassword,
    password,
    history,
  ])

  const handlePasswordChange = React.useCallback(
    ({ isValid, password }: NewPasswordValues) => {
      setPassword(password)
      setIsPasswordValid(isValid)
    },
    [],
  )

  const onContinueClicked = React.useCallback(async () => {
    if (currentStep === 'currentPassword' && extensionPassword) {
      return await checkImportPassword()
    }

    if (currentStep === 'newPassword' && isPasswordValid) {
      return await importWallet()
    }
  }, [
    currentStep,
    extensionPassword,
    isPasswordValid,
    importWallet,
    checkImportPassword,
  ])

  const handleKeyDown = React.useCallback(
    (event: React.KeyboardEvent<HTMLElement>) => {
      if (event.key === 'Enter') {
        onContinueClicked()
      }
    },
    [onContinueClicked],
  )

  const pageText = {
    currentPassword: {
      title: getLocale(S.BRAVE_WALLET_METAMASK_EXTENSION_DETECTED),
      description: getLocale(
        S.BRAVE_WALLET_METAMASK_EXTENSION_IMPORT_DESCRIPTION,
      ),
    },
    newPassword: {
      title: getLocale(S.BRAVE_WALLET_CREATE_PASSWORD_TITLE),
      description: getLocale(S.BRAVE_WALLET_CREATE_PASSWORD_DESCRIPTION),
    },
  }[currentStep]

  // Render
  if (isCreatingWallet) {
    return <OnboardingCreatingWallet />
  }

  return (
    <OnboardingContentLayout>
      <Column
        width='100%'
        gap='24px'
      >
        <Column
          width='100%'
          gap='4px'
          margin='0px 0px 8px 0px'
        >
          <Text
            variant='heading.display3'
            textColor='primary'
          >
            {pageText.title}
          </Text>
          <Text
            variant='large.regular'
            textColor='secondary'
          >
            {pageText.description}
          </Text>
        </Column>

        {isCheckingExtensions && (
          <Column width='100%'>
            <LoadingSkeleton
              width={375}
              height={168}
            />
          </Column>
        )}

        {!isCheckingExtensions && currentStep === 'currentPassword' && (
          <Column
            width='100%'
            gap='24px'
          >
            <Column
              width='100%'
              gap='4px'
            >
              <Row justifyContent='flex-start'>
                <Text
                  variant='default.semibold'
                  textColor='primary'
                >
                  {getLocale(S.BRAVE_WALLET_INPUT_LABEL_PASSWORD)}
                </Text>
              </Row>
              <PasswordInput
                autoFocus={true}
                onChange={(password) => {
                  setExtensionPassword(password)
                  setExtensionPasswordError('')
                }}
                value={extensionPassword}
                error={importWalletError || ''}
                hasError={!!importWalletError}
                onKeyDown={handleKeyDown}
                placeholder={getLocale(
                  S.BRAVE_WALLET_METAMASK_PASSWORD_INPUT_PLACEHOLDER,
                )}
                name='extensionPassword'
              />
            </Column>
            <SecondaryButton
              kind='plain-faint'
              onClick={() => history.push(WalletRoutes.OnboardingRestoreWallet)}
            >
              {getLocale(S.BRAVE_WALLET_IMPORT_WITH_RECOVERY_PHRASE)}
            </SecondaryButton>
          </Column>
        )}

        {currentStep === 'newPassword' && (
          <Column
            width='100%'
            gap='16px'
          >
            <NewPasswordInput
              autoFocus={true}
              onSubmit={importWallet}
              onChange={handlePasswordChange}
            />
            {importWalletError && <ErrorText>{importWalletError}</ErrorText>}
          </Column>
        )}

        {!isCheckingExtensions && (
          <Row>
            <Button
              onClick={onContinueClicked}
              size='large'
              isDisabled={
                isCheckingImportPassword
                || (currentStep === 'currentPassword' && !extensionPassword)
                || (currentStep === 'newPassword' && !isPasswordValid)
              }
              isLoading={isCheckingImportPassword}
            >
              {getLocale(S.BRAVE_WALLET_BUTTON_CONTINUE)}
            </Button>
          </Row>
        )}
      </Column>
    </OnboardingContentLayout>
  )
}
