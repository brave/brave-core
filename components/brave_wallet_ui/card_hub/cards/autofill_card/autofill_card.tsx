// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { skipToken } from '@reduxjs/toolkit/query'
import { showAlert } from '@brave/nala/react/alertCenter'
import Icon from '@brave/nala/react/icon'

// Utils
import { getLocale } from '$web-common/locale'
import { type AutofillCardSummary } from '$wallet/constants/types'

// Queries
import { useGetAutofillCardSecretsQuery } from '$wallet/common/slices/api.slice'

// Hooks
import { useTemporaryCopyToClipboard } from '$wallet/common/hooks/use-copy-to-clipboard'

// Components
import { Card } from '../card'

// Styled Components
import {
  AutofillCardBackground,
  CardDetailValue,
  CardNumberValue,
  DetailsButton,
  FieldLabel,
  IconButton,
  MastercardLogo,
  VisaLogo,
  SummaryProviderMark,
} from './autofill_card.style'
import { Column, Row, Text } from '$wallet/components/shared/style'

interface Props {
  card: AutofillCardSummary
  // Keeps the details face mounted. Stays true through the close animation
  // so the card does not snap back to the stack summary while it moves.
  expanded?: boolean
  // False as soon as the details screen starts closing. Masks the number
  // and CVV without waiting for the card to finish returning to the stack.
  detailsOpen?: boolean
  onClick?: () => void
  locked?: boolean
}

// Cover the card number and CVV again after this long with no pointer
// or keyboard input, so a revealed card is not left on screen.
const detailsIdleMs = 30_000
const maskedCvv = '•••'

// Methods
const groupDigits = (value: string) => {
  return value.replace(/(.{4})/g, '$1 ').trim()
}

const maskedCardNumber = (lastFour: string) => {
  return `•••• •••• •••• ${lastFour}`
}

const SummaryProvider = ({ provider }: { provider: string }) => {
  if (provider.toLowerCase() === 'mastercard') {
    return <MastercardLogo />
  }
  if (provider.toLowerCase() === 'visa') {
    return <VisaLogo />
  }
  // Default to the provider name,
  // we can add more providers here in the future.
  return <SummaryProviderMark>{provider}</SummaryProviderMark>
}

export const AutofillCard = (props: Props) => {
  const { card, expanded = false, detailsOpen = true, onClick, locked } = props

  // State
  const [detailsShown, setDetailsShown] = React.useState(false)

  // Queries
  // skipToken unsubscribes the secrets query, which drops the cached
  // card number and CVV. They load only while the details screen is
  // open and the user has tapped Show details.
  const { data: secrets } = useGetAutofillCardSecretsQuery(
    expanded && detailsOpen && detailsShown ? card.id : skipToken,
  )

  // Hooks
  // Confidential copy writes through the wallet service and clears the
  // clipboard after 5 seconds. The toast below says "Copied!" only.
  const { temporaryCopyToClipboard } = useTemporaryCopyToClipboard(5000, true)

  // Effects
  // Mask as soon as the details screen closes, including during the
  // animation back to the stack. The next open then starts covered.
  React.useEffect(() => {
    if (!expanded || !detailsOpen) {
      setDetailsShown(false)
    }
  }, [expanded, detailsOpen])

  React.useEffect(() => {
    if (!detailsShown) {
      return
    }
    let timer = window.setTimeout(() => setDetailsShown(false), detailsIdleMs)
    const resetIdleTimer = () => {
      window.clearTimeout(timer)
      timer = window.setTimeout(() => setDetailsShown(false), detailsIdleMs)
    }
    window.addEventListener('pointerdown', resetIdleTimer)
    window.addEventListener('keydown', resetIdleTimer)
    return () => {
      window.clearTimeout(timer)
      window.removeEventListener('pointerdown', resetIdleTimer)
      window.removeEventListener('keydown', resetIdleTimer)
    }
  }, [detailsShown])

  // Methods
  const copyValue = (
    event: React.MouseEvent<HTMLButtonElement>,
    value: string,
  ) => {
    event.stopPropagation()
    void temporaryCopyToClipboard(value).then(() => {
      showAlert({
        type: 'success',
        content: getLocale(S.BRAVE_WALLET_BUTTON_COPIED),
        actions: [],
      })
    })
  }

  const onToggleDetails = (event: React.MouseEvent<HTMLButtonElement>) => {
    event.stopPropagation()
    setDetailsShown((shown) => !shown)
  }

  const revealRequested = detailsOpen && detailsShown

  return (
    <Card
      onClick={onClick}
      locked={locked}
    >
      <AutofillCardBackground />
      <Column
        alignItems='flex-start'
        justifyContent='flex-start'
        width='100%'
        height='100%'
      >
        <Row
          justifyContent='space-between'
          padding='8px 16px'
        >
          <Row
            justifyContent='flex-start'
            width='unset'
            gap='8px'
          >
            <SummaryProvider provider={card.cardProvider} />
            {!expanded && (
              <Text
                variant='default.semibold'
                textColor='white'
              >
                {card.nameOnCard}
              </Text>
            )}
          </Row>
          {!expanded && (
            <CardNumberValue
              textColor='white'
              variant='monospace.small'
            >
              {'•••• '}
              {card.lastFour}
            </CardNumberValue>
          )}
        </Row>
        {expanded && (
          <Column
            justifyContent='space-between'
            alignItems='flex-start'
            padding='18px 16px'
            width='100%'
            height='100%'
          >
            <Column
              alignItems='flex-start'
              width='100%'
              gap='16px'
            >
              <Text
                variant='default.semibold'
                textColor='white'
              >
                {card.nameOnCard}
              </Text>
              <Row
                justifyContent='space-between'
                alignItems='flex-end'
              >
                <Column
                  alignItems='flex-start'
                  gap='2px'
                >
                  <FieldLabel
                    variant='xSmall.regular'
                    textColor='white'
                  >
                    {getLocale(S.BRAVE_WALLET_AUTOFILL_CARD_NUMBER)}
                  </FieldLabel>
                  <Row
                    justifyContent='flex-start'
                    width='unset'
                    gap='8px'
                  >
                    <CardNumberValue
                      textColor='white'
                      variant='monospace.default'
                    >
                      {revealRequested && secrets?.cardNumber
                        ? groupDigits(secrets.cardNumber)
                        : maskedCardNumber(card.lastFour)}
                    </CardNumberValue>
                    {revealRequested && secrets?.cardNumber && (
                      <IconButton
                        type='button'
                        aria-label={getLocale(S.BRAVE_WALLET_BUTTON_COPY)}
                        onClick={(event) =>
                          copyValue(event, secrets.cardNumber)
                        }
                      >
                        <Icon name='copy' />
                      </IconButton>
                    )}
                  </Row>
                </Column>
                <DetailsButton
                  type='button'
                  onClick={onToggleDetails}
                >
                  <Icon name={revealRequested ? 'eye-off' : 'eye-on'} />
                  {getLocale(
                    revealRequested
                      ? S.BRAVE_WALLET_AUTOFILL_CARD_HIDE_DETAILS
                      : S.BRAVE_WALLET_AUTOFILL_CARD_SHOW_DETAILS,
                  )}
                </DetailsButton>
              </Row>
            </Column>
            <Row
              justifyContent='flex-start'
              gap='28px'
            >
              <Column
                alignItems='flex-start'
                width='unset'
                gap='2px'
              >
                <FieldLabel
                  variant='xSmall.regular'
                  textColor='white'
                >
                  {getLocale(S.BRAVE_WALLET_AUTOFILL_CARD_EXPIRATION)}
                </FieldLabel>
                <CardDetailValue
                  textColor='white'
                  variant='monospace.small'
                >
                  {card.expirationDate}
                </CardDetailValue>
              </Column>
              <Column
                alignItems='flex-start'
                width='unset'
                gap='2px'
              >
                <FieldLabel
                  variant='xSmall.regular'
                  textColor='white'
                >
                  {getLocale(S.BRAVE_WALLET_AUTOFILL_CARD_CVV)}
                </FieldLabel>
                <Row
                  justifyContent='flex-start'
                  width='unset'
                  gap='8px'
                >
                  <CardDetailValue
                    textColor='white'
                    variant='monospace.small'
                  >
                    {revealRequested && secrets?.cvv ? secrets.cvv : maskedCvv}
                  </CardDetailValue>
                  {revealRequested && secrets?.cvv && (
                    <IconButton
                      type='button'
                      aria-label={getLocale(S.BRAVE_WALLET_BUTTON_COPY)}
                      onClick={(event) => copyValue(event, secrets.cvv)}
                    >
                      <Icon name='copy' />
                    </IconButton>
                  )}
                </Row>
              </Column>
            </Row>
          </Column>
        )}
      </Column>
    </Card>
  )
}
