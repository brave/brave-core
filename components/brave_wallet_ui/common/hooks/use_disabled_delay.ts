// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'

// How long a confirmation control ignores clicks after it appears, or after
// a new request replaces the current one.
export const CONFIRMATION_DISABLED_DELAY_MS = 500

/**
 * True while a confirmation control should ignore clicks.
 * Starts disabled, then enables after `delayMs`. Pass a stable request id as
 * `resetKey` so a new request in the same panel starts the delay again.
 * Cancel and reject actions should not use this.
 */
export function useDisabledDelay(
  resetKey?: unknown,
  delayMs: number = CONFIRMATION_DISABLED_DELAY_MS,
): boolean {
  // Never equals `resetKey`, so the control is disabled on first paint.
  const [enabledKey, setEnabledKey] = React.useState<unknown>(() =>
    Symbol('confirmation-delay'),
  )

  React.useEffect(() => {
    const timer = window.setTimeout(() => {
      setEnabledKey(resetKey)
    }, delayMs)
    return () => {
      window.clearTimeout(timer)
    }
  }, [resetKey, delayMs])

  // A new `resetKey` stops matching `enabledKey` on this render, before the
  // effect restarts the timer, so the new request cannot accept a click.
  return !Object.is(enabledKey, resetKey)
}
