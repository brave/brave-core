/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_TEST_FAKE_CLIENT_PROCESS_IDENTITY_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_TEST_FAKE_CLIENT_PROCESS_IDENTITY_H_

#include <string>

#include "base/functional/callback.h"
#include "base/process/process_handle.h"
#include "brave/components/brave_vpn/app/v2/shared/client_process_identity.h"

namespace brave_vpn::v2 {

// FakeClientProcessIdentity is a fake identity which describes whatever
// peer the test says is connecting. ConnectionInfo is never read, which is the
// point: a test can name any pid and choose any verdict without fabricating the
// kernel credentials each platform carries them in.
class FakeClientProcessIdentity : public ClientProcessIdentity {
 public:
  using FakeVerificationResultProvider =
      base::RepeatingCallback<ClientProcessIdentity::VerificationResult()>;

  FakeClientProcessIdentity(base::ProcessId pid,
                            FakeVerificationResultProvider result_provider,
                            bool is_same_process);

  // ClientProcessIdentity overrides:
  std::string GetDescription() const override;
  bool IsSameProcess(const ClientProcessIdentity& other) const override;
  void Verify(VerificationResponseCallback callback) const override;

 private:
  ~FakeClientProcessIdentity() override;

  FakeVerificationResultProvider verification_result_;
  bool is_same_process_;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_TEST_FAKE_CLIENT_PROCESS_IDENTITY_H_
