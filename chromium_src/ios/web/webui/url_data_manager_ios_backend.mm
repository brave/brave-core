/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "ios/web/webui/url_data_manager_ios_backend.h"

// Runs after upstream's set_add_content_security_policy(false), so a source
// that opts in gets the CSP header.
#define ShouldDenyXFrameOptions ShouldDenyXFrameOptions());  \
  job->set_content_security_policy_frame_source(             \
      source->source()->GetContentSecurityPolicyFrameSrc()); \
  job->set_add_content_security_policy(                      \
      source->source()->ShouldAddContentSecurityPolicy());   \
        void(void

#include <ios/web/webui/url_data_manager_ios_backend.mm>

#undef ShouldDenyXFrameOptions
