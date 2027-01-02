/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/common/v2/test/fake_server_process_identity.h"

#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/process/process.h"
#include "base/process/process_handle.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "brave/components/brave_vpn/common/v2/server_process_identity.h"
#include "build/build_config.h"
#include "mojo/public/cpp/platform/platform_handle.h"

namespace brave_vpn::v2 {

FakeServerProcessIdentity::FakeServerProcessIdentity(
    ServerProcessIdentity::VerificationResult result)
#if BUILDFLAG(IS_WIN)
    : ServerProcessIdentity(AccountScope::kAnyAccount,
                            base::Process{},
                            /*is_server_privileged=*/false),
#elif BUILDFLAG(IS_LINUX)
    : ServerProcessIdentity(AccountScope::kAnyAccount,
                            base::kNullProcessId,
                            base::Time{},
                            /*is_server_privileged=*/false),
#elif BUILDFLAG(IS_MAC)
    : ServerProcessIdentity(AccountScope::kAnyAccount,
                            mojo::PlatformHandle{},
                            mojo::PlatformHandle{}),
#endif  // BUILDFLAG(IS_MAC)
      result_(result) {
}

FakeServerProcessIdentity::~FakeServerProcessIdentity() = default;

void FakeServerProcessIdentity::Verify(VerificationResponseCallback callback) {
  CHECK(callback);
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(std::move(callback), result_));
}

}  // namespace brave_vpn::v2
