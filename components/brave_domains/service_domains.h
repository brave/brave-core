// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_DOMAINS_SERVICE_DOMAINS_H_
#define BRAVE_COMPONENTS_BRAVE_DOMAINS_SERVICE_DOMAINS_H_

#include <string>

#include "base/command_line.h"
#include "url/gurl.h"

namespace brave_domains {

// A Java counterpart will be generated for this enum.
// GENERATED_JAVA_ENUM_PACKAGE: org.chromium.brave.browser.util
enum ServicesEnvironment { DEV, STAGING, PROD };

// Gets production services domain, or returns staging or dev
// domain if relevant cli parameter is present.
// When prefix is provided,
// CLI param syntax is env-[prefix]={dev,staging,prod}.
// Prefix should not end in the "." separator.
//
// When prefix is empty, returns base production services domain.
//
// All domains can be overridden globally via
// CLI param syntax is brave-services-env={dev,staging,prod}.
//
// Precedence is:
// 1. Prefix specific CLI overrides
// 2. Global CLI overrides overrides
// 3. Default env override parameter
// 4. Default env (production)
std::string GetServicesDomain(
    std::string prefix,
    ServicesEnvironment env_value_default_override = PROD,
    base::CommandLine* command_line = base::CommandLine::ForCurrentProcess());

// Returns the origin URL for the services domain with the given prefix.
//
// If --brave-services-override-[prefix]=<url> is present and <url> is a valid
// https URL, or an http URL whose host is localhost, its origin is returned
// (any path, query or fragment is dropped). URLs containing a username or
// password are rejected.
// This override takes precedence over all env switches.
//
// Otherwise, returns https://[GetServicesDomain(prefix, ...)].
GURL GetServicesOrigin(
    std::string prefix,
    ServicesEnvironment env_value_default_override = PROD,
    base::CommandLine* command_line = base::CommandLine::ForCurrentProcess());

}  // namespace brave_domains

#endif  // BRAVE_COMPONENTS_BRAVE_DOMAINS_SERVICE_DOMAINS_H_
