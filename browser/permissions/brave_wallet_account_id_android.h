/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_PERMISSIONS_BRAVE_WALLET_ACCOUNT_ID_ANDROID_H_
#define BRAVE_BROWSER_PERMISSIONS_BRAVE_WALLET_ACCOUNT_ID_ANDROID_H_

#include <jni.h>

#include "base/android/jni_bytebuffer.h"
#include "base/android/scoped_java_ref.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"

namespace brave_wallet {

// Deserializes an `AccountId` from a java.nio.ByteBuffer produced by
// `org.chromium.brave_wallet.mojom.AccountId.serialize()`. Returns null when
// the buffer doesn't hold a valid `AccountId`.
inline mojom::AccountIdPtr AccountIdFromJavaByteBuffer(
    JNIEnv* env,
    const base::android::JavaRef<jobject>& buffer) {
  auto bytes = base::android::JavaByteBufferToSpan(env, buffer);
  mojom::AccountIdPtr account_id;
  if (!mojom::AccountId::Deserialize(bytes.data(), bytes.size(), &account_id)) {
    return nullptr;
  }
  return account_id;
}

}  // namespace brave_wallet

#endif  // BRAVE_BROWSER_PERMISSIONS_BRAVE_WALLET_ACCOUNT_ID_ANDROID_H_
