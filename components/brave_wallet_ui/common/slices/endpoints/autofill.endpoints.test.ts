// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { renderHook, waitFor } from '@testing-library/react'

// queries
import {
  useGetAutofillCardSecretsQuery,
  useGetAutofillCardsQuery,
} from '../api.slice'

// utils
import {
  createMockStore,
  renderHookOptionsWithMockStore,
} from '$wallet/utils/test-utils'

describe('api slice autofill card endpoints', () => {
  it('lists saved cards without the card number or CVV', async () => {
    const store = createMockStore({})

    const { result } = renderHook(
      () => useGetAutofillCardsQuery(),
      renderHookOptionsWithMockStore(store),
    )

    await waitFor(() => {
      expect(result.current.data).toEqual([
        {
          id: 'card-1',
          nameOnCard: 'John Doe',
          lastFour: '1111',
          expirationDate: '08/2028',
          cardProvider: 'Visa',
        },
        {
          id: 'card-2',
          nameOnCard: 'John Doe',
          lastFour: '4444',
          expirationDate: '03/2027',
          cardProvider: 'Mastercard',
        },
      ])
    })
    expect(JSON.stringify(result.current.data)).not.toMatch(/cardNumber|cvv/)
  })

  it('loads the card number and CVV for one card', async () => {
    const store = createMockStore({})

    const { result, unmount } = renderHook(
      () => useGetAutofillCardSecretsQuery('card-1'),
      renderHookOptionsWithMockStore(store),
    )

    await waitFor(() => {
      expect(result.current.data).toEqual({
        cardNumber: '4111111111111111',
        cvv: '123',
      })
    })

    unmount()

    await waitFor(() => {
      expect(JSON.stringify(store.getState().walletApi)).not.toContain(
        '4111111111111111',
      )
    })
  })
})
