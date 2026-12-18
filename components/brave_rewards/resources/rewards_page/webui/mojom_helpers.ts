/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import type * as mojo from 'gen/mojo/public/mojom/base/time.mojom.m.js'
import { mojoTimeToJSDate } from '$web-common/mojomUtils'

import * as mojom from './mojom'

import {
  AdType,
  Notification,
  ExternalWalletDisconnectedNotification,
} from '../lib/app_store'

import {
  ExternalWalletProvider,
  externalWalletProviderFromString,
} from '../../shared/lib/external_wallet'

// Converts a mojo Time value to a JS time ms value.
export function convertMojoTime(time?: mojo.Time | null) {
  if (!time || time.internalValue === BigInt(0)) {
    return 0
  }

  return mojoTimeToJSDate(time).getTime() || 0
}

// Ensures that the specified object literal matches some type |T|
function create<T>(obj: T): T {
  return obj
}

// Converts a notification object coming from the extension API into an instance
// of the |Notification| type. If the object cannot be converted, |null| is
// returned.
export function mapNotification(
  obj: mojom.RewardsNotification,
): Notification | null {
  const baseProps = {
    id: obj.id,
    timeStamp: convertMojoTime(obj.timestamp),
  }

  switch (obj.type) {
    case mojom.RewardsNotificationType.kTipsProcessed:
      return {
        ...baseProps,
        type: 'monthly-tip-completed',
      }
    case mojom.RewardsNotificationType.kGeneral:
      switch (obj.args[0]) {
        case 'wallet_disconnected': {
          const provider = externalWalletProviderFromString(obj.args[1] || '')
          if (!provider) {
            return null
          }
          return create<ExternalWalletDisconnectedNotification>({
            ...baseProps,
            type: 'external-wallet-disconnected',
            provider,
          })
        }
      }
      break
  }

  return null
}

// Converts an AdType value into a mojo enum value.
export function convertAdType(adType: AdType) {
  switch (adType) {
    case 'new-tab-page':
      return mojom.AdType.kNewTabPageAd
    case 'notification':
      return mojom.AdType.kNotificationAd
  }
}

// Converts a mojo AdType enum value into an AdType string.
export function adTypeFromMojom(type: mojom.AdType): AdType | null {
  switch (type) {
    case mojom.AdType.kNotificationAd:
      return 'notification'
    case mojom.AdType.kNewTabPageAd:
      return 'new-tab-page'
    default:
      return null
  }
}

// Converts a mojo PublisherStatus to a list of wallet providers.
export function walletProvidersFromPublisherStatus(
  value: number,
): ExternalWalletProvider[] {
  switch (value) {
    case mojom.PublisherStatus.BITFLYER_VERIFIED:
      return ['bitflyer']
    case mojom.PublisherStatus.UPHOLD_VERIFIED:
      return ['uphold']
  }
  return []
}
