// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.
export const MAX_UINT256 =
  '0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff'

// Placeholder contract address used for native asset (ETH, BNB, XDAI) by 0x,
// CoW protocol, etc.
export const NATIVE_EVM_ASSET_CONTRACT_ADDRESS =
  '0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee'

export const WRAPPED_SOL_CONTRACT_ADDRESS =
  'So11111111111111111111111111111111111111112'

export const POLYGON_NATIVE_ASSET_CONTRACT_ADDRESS =
  '0x0000000000000000000000000000000000001010'

/**
 * Set this as a token's coingecko id to flag the token as "unknown"
 * This will allow for fallback UI when we do have all the required token info
 */
export const UNKNOWN_TOKEN_COINGECKO_ID = 'UNKNOWN_TOKEN'

/**
 * use this ID to prevent looking up a token's price on coingecko
 */
export const SKIP_PRICE_LOOKUP_COINGECKO_ID = 'skip-coingecko-price'

/**
 * Fiat value threshold for hidding small balances on the portolio view.
 * This may turn into a pref in the future.
 */
export const HIDE_SMALL_BALANCES_FIAT_THRESHOLD = 1

/**
 * How long the panel has to be uncovered before the user can continue after
 * another window covered it, so a press made while it was still covered
 * cannot count.
 */
export const OCCLUSION_GRACE_PERIOD_MS = 1000
