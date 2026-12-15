/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "chrome/browser/privacy_sandbox/privacy_sandbox_settings_factory.h"

#include <memory>

#include "components/privacy_sandbox/privacy_sandbox_settings.h"

namespace {

// Replaces `PrivacySandboxSettingsImpl`, so that nothing is attested.
class BravePrivacySandboxSettings
    : public privacy_sandbox::PrivacySandboxSettings {
 public:
  bool IsEventReportingDestinationAttested(
      const url::Origin& destination_origin) const override {
    return false;
  }
};

}  // namespace

#include <chrome/browser/privacy_sandbox/privacy_sandbox_settings_factory.cc>
