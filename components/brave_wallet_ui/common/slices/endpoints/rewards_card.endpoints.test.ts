// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { act, renderHook, waitFor } from '@testing-library/react'

// queries and mutations
import {
  useFreezeRewardsCardMutation,
  useGetIsRewardsCardFrozenQuery,
  useUnfreezeRewardsCardMutation,
} from '../api.slice'

// utils
import {
  createMockStore,
  renderHookOptionsWithMockStore,
} from '../../../utils/test-utils'

const cardId = 'brave-rewards-card'

describe('rewards card endpoints', () => {
  it('freezes and unfreezes one card id', async () => {
    const store = createMockStore({})

    const query = renderHook(
      () => useGetIsRewardsCardFrozenQuery(cardId),
      renderHookOptionsWithMockStore(store),
    )
    await waitFor(() => expect(query.result.current.isSuccess).toBe(true))
    expect(query.result.current.data).toBe(false)

    const freeze = renderHook(
      () => useFreezeRewardsCardMutation(),
      renderHookOptionsWithMockStore(store),
    )
    await act(async () => {
      await freeze.result.current[0](cardId).unwrap()
    })
    await waitFor(() => expect(query.result.current.data).toBe(true))

    const otherCard = renderHook(
      () => useGetIsRewardsCardFrozenQuery('other-card'),
      renderHookOptionsWithMockStore(store),
    )
    await waitFor(() => expect(otherCard.result.current.isSuccess).toBe(true))
    expect(otherCard.result.current.data).toBe(false)

    const unfreeze = renderHook(
      () => useUnfreezeRewardsCardMutation(),
      renderHookOptionsWithMockStore(store),
    )
    await act(async () => {
      await unfreeze.result.current[0](cardId).unwrap()
    })
    await waitFor(() => expect(query.result.current.data).toBe(false))
  })
})
