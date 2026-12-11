// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// types
import {
  AutofillCardSecrets,
  AutofillCardSummary,
} from '$wallet/constants/types'
import { WalletApiEndpointBuilderParams } from '../api-base.slice'

// utils
import { handleEndpointError } from '$wallet/utils/api-utils'

// Saved cards are not on the wallet API yet, so Storybook and tests
// hang these methods off the mocked proxy. The cast stays until the
// real mojom methods exist.
type ApiWithAutofillCards = {
  getAutofillCards?: () => Promise<AutofillCardSummary[]>
  getAutofillCardSecrets?: (
    id: string,
  ) => Promise<AutofillCardSecrets | undefined>
}

// handleEndpointError logs the raw error. Pass a fresh Error so a failed
// fetch cannot print a card number or CVV.
const safeAutofillError = (endpoint: string, message: string) => {
  return handleEndpointError(endpoint, message, new Error(message))
}

// Copy only the summary fields. A caller that returns the full card
// must not land cardNumber or cvv in the list cache.
const toCardSummary = (
  card: AutofillCardSummary & Partial<AutofillCardSecrets>,
): AutofillCardSummary => {
  return {
    id: card.id,
    nameOnCard: card.nameOnCard,
    lastFour: card.lastFour || card.cardNumber?.slice(-4) || '',
    expirationDate: card.expirationDate,
    cardProvider: card.cardProvider,
  }
}

export const autofillCardEndpoints = ({
  query,
}: WalletApiEndpointBuilderParams) => {
  return {
    getAutofillCards: query<AutofillCardSummary[], void>({
      queryFn: async (arg, { endpoint }, extraOptions, baseQuery) => {
        try {
          const { data: api } = baseQuery(undefined)
          const getAutofillCards = (api as ApiWithAutofillCards)
            .getAutofillCards
          // The browser API does not expose saved cards yet. Storybook and
          // tests provide the method on the mocked proxy.
          if (!getAutofillCards) {
            return {
              data: [],
            }
          }
          const cards = await getAutofillCards()
          return {
            data: cards.map(toCardSummary),
          }
        } catch {
          return safeAutofillError(endpoint, 'Failed to get autofill cards')
        }
      },
      providesTags: ['AutofillCards'],
    }),
    getAutofillCardSecrets: query<AutofillCardSecrets | null, string>({
      queryFn: async (id, { endpoint }, extraOptions, baseQuery) => {
        try {
          const { data: api } = baseQuery(undefined)
          const getAutofillCardSecrets = (api as ApiWithAutofillCards)
            .getAutofillCardSecrets
          if (!getAutofillCardSecrets) {
            return {
              data: null,
            }
          }
          const secrets = await getAutofillCardSecrets(id)
          if (!secrets) {
            return {
              data: null,
            }
          }
          // Return a new object with only the secret fields, so extra
          // properties from the proxy cannot be cached alongside them.
          return {
            data: {
              cardNumber: secrets.cardNumber,
              cvv: secrets.cvv,
            },
          }
        } catch {
          return safeAutofillError(
            endpoint,
            'Failed to get autofill card details',
          )
        }
      },
      // Remove the card number and CVV as soon as the details view
      // unsubscribes, instead of keeping them for the default 60s.
      keepUnusedDataFor: 0,
    }),
  }
}
