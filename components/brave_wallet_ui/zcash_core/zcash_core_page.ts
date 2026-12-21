// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// chrome-untrusted://zcash-core/. Owns the mojo endpoints of the ZCash core.

import {
  ZCashCoreHost,
  ZCashCoreInterface,
  ZCashCoreReceiver,
} from 'gen/brave/components/brave_wallet/common/zcash_core.mojom.m.js'

// Must match kMockCallPrefix in zcash_core_browsertest.cc.
const kMockCallPrefix = 'zcash-core mock: '

class ZCashCoreImpl implements ZCashCoreInterface {
  async mockCall(
    input: string,
  ): Promise<{ result: string | null; error: string | null }> {
    return { result: kMockCallPrefix + input, error: null }
  }

  async placeholderCallForTesting(): Promise<{
    result: string | null
    error: string | null
  }> {
    return new Promise<never>(() => {})
  }
}

const receiver = new ZCashCoreReceiver(new ZCashCoreImpl())
ZCashCoreHost.getRemote().bindCore(receiver.$.bindNewPipeAndPassRemote())
