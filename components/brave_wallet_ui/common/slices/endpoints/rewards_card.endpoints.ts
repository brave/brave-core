// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// types
import { WalletApiEndpointBuilderParams } from '../api-base.slice'

// The mock API proxy owns this state until a core API exists.
type RewardsCardFreezeApi = {
  getIsRewardsCardFrozen?: (cardId: string) => Promise<boolean>
  freezeRewardsCard?: (cardId: string) => Promise<boolean>
  unfreezeRewardsCard?: (cardId: string) => Promise<boolean>
}

export function rewardsCardApiEndpoints({
  mutation,
  query,
}: WalletApiEndpointBuilderParams) {
  return {
    getIsRewardsCardFrozen: query<boolean, string>({
      queryFn: async (cardId, _api, _extraOptions, baseQuery) => {
        const api = baseQuery(undefined).data as RewardsCardFreezeApi
        return {
          data: api.getIsRewardsCardFrozen
            ? await api.getIsRewardsCardFrozen(cardId)
            : false,
        }
      },
      providesTags: (result, error, cardId) => [
        { type: 'RewardsCardFrozen', id: cardId },
      ],
    }),
    freezeRewardsCard: mutation<boolean, string>({
      queryFn: async (cardId, _api, _extraOptions, baseQuery) => {
        const api = baseQuery(undefined).data as RewardsCardFreezeApi
        if (api.freezeRewardsCard) {
          return { data: await api.freezeRewardsCard(cardId) }
        }
        return { data: false }
      },
      invalidatesTags: (result, error, cardId) => [
        { type: 'RewardsCardFrozen', id: cardId },
      ],
    }),
    unfreezeRewardsCard: mutation<boolean, string>({
      queryFn: async (cardId, _api, _extraOptions, baseQuery) => {
        const api = baseQuery(undefined).data as RewardsCardFreezeApi
        if (api.unfreezeRewardsCard) {
          return { data: await api.unfreezeRewardsCard(cardId) }
        }
        return { data: false }
      },
      invalidatesTags: (result, error, cardId) => [
        { type: 'RewardsCardFrozen', id: cardId },
      ],
    }),
  } as const
}
