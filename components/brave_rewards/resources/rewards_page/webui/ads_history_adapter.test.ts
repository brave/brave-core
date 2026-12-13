/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as mojom from './mojom'
import { createAdsHistoryAdapter } from './ads_history_adapter'

const testDate = Date.UTC(
  /*year=*/ 2026,
  /*monthIndex=*/ 7,
  /*date=*/ 13,
  /*hours=*/ 12,
)

describe('AdsHistoryAdapter', () => {
  it('converts createdAt to JS milliseconds when items are set', () => {
    const adapter = createAdsHistoryAdapter()

    const item: mojom.AdHistoryItemInfo = {
      createdAt: {
        internalValue: 13431096000000000n,
      },
      type: mojom.AdType.kNotificationAd,
      confirmationType: mojom.ConfirmationType.kViewedImpression,
      placementId: 'test-placement',
      creativeInstanceId: 'test-creative',
      creativeSetId: 'test-set',
      campaignId: 'test-campaign',
      advertiserId: 'test-advertiser',
      segment: '',
      title: 'Test advertisement',
      description: 'Test description',
      targetUrl: {
        url: 'https://example.com',
      },
      likeAdReaction: mojom.ReactionType.kNeutral,
      isSaved: false,
      isFlagged: false,
      likeSegmentReaction: mojom.ReactionType.kNeutral,
    }

    adapter.setItems([item])

    const items = adapter.getItems()

    expect(items).toHaveLength(1)
    expect(items[0].createdAt).toBe(testDate)
  })
})
