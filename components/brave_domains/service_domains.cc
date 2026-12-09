// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_domains/service_domains.h"

#include <string>

#include "base/command_line.h"
#include "base/containers/fixed_flat_map.h"
#include "base/containers/fixed_flat_set.h"
#include "base/containers/map_util.h"
#include "base/logging.h"
#include "base/notreached.h"
#include "base/strings/strcat.h"
#include "brave/components/brave_domains/buildflags.h"
#include "brave/components/brave_domains/constants.h"
#include "net/base/url_util.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace brave_domains {

namespace {

constexpr char kBraveServicesSwitchValueDev[] = "dev";
constexpr char kBraveServicesSwitchValueStaging[] = "staging";
constexpr char kBraveServicesSwitchValueProduction[] = "prod";
constexpr char kBraveServicesEnvironmentSwitch[] = "brave-services-env";

bool IsAllowedOverrideOrigin(const GURL& url) {
  if (!url.is_valid() || url.has_username() || url.has_password()) {
    return false;
  }
  if (url.SchemeIs(url::kHttpsScheme)) {
    return true;
  }
  return url.SchemeIs(url::kHttpScheme) && net::IsLocalhost(url);
}

std::string GetServicesDomainForSwitchValue(std::string env_from_switch) {
  if (env_from_switch == kBraveServicesSwitchValueStaging) {
    return BUILDFLAG(BRAVE_SERVICES_STAGING_DOMAIN);
  }
  if (env_from_switch == kBraveServicesSwitchValueDev) {
    return BUILDFLAG(BRAVE_SERVICES_DEV_DOMAIN);
  }
  // Default to production
  return BUILDFLAG(BRAVE_SERVICES_PRODUCTION_DOMAIN);
}

bool IsValidSwitchValue(std::string value) {
  static constexpr auto kAllowedSwitchValues =
      base::MakeFixedFlatSet<std::string_view>(
          {kBraveServicesSwitchValueDev, kBraveServicesSwitchValueStaging,
           kBraveServicesSwitchValueProduction});
  return kAllowedSwitchValues.contains(value);
}

void MaybeWarnSwitchValue(std::string key, std::string value) {
  if (!value.empty()) {
    if (!IsValidSwitchValue(value)) {
      LOG(ERROR) << "The switch value for --" << key << " is \"" << value
                 << "\" which is not a valid value, please provide"
                 << " either \"" << kBraveServicesSwitchValueDev << "\", \""
                 << kBraveServicesSwitchValueStaging << "\", or \""
                 << kBraveServicesSwitchValueProduction << "\" (default).";
    } else {
      // It's useful to have this in the logs. This should be a temporary
      // dev or debug tool and not a permanent situation for a user.
      LOG(WARNING) << "Services domain(s) was overriden with the parameter: --"
                   << key << " and value \"" << value << "\"";
    }
  }
}

#if !defined(OFFICIAL_BUILD)
std::string_view ConvertEnvironmentToString(
    brave_domains::ServicesEnvironment env) {
  static constexpr auto kEnvs = base::MakeFixedFlatMap<
      brave_domains::ServicesEnvironment, std::string_view>(
      {{brave_domains::ServicesEnvironment::DEV, kBraveServicesSwitchValueDev},
       {brave_domains::ServicesEnvironment::STAGING,
        kBraveServicesSwitchValueStaging},
       {brave_domains::ServicesEnvironment::PROD,
        kBraveServicesSwitchValueProduction}});

  auto* value = base::FindOrNull(kEnvs, env);
  CHECK(value);
  return *value;
}
#endif

}  // namespace

std::string GetServicesDomain(
    std::string prefix,
    ServicesEnvironment env_value_default_override,
    base::CommandLine*
        command_line /* = base::CommandLine::ForCurrentProcess() */) {
  // Default to production
  std::string env_value = kBraveServicesSwitchValueProduction;

  // If a default parameter was supplied, use that instead, but only
  // for unofficial builds.
#if !defined(OFFICIAL_BUILD)
  env_value = ConvertEnvironmentToString(env_value_default_override);
#endif

  // If a global value was supplied via CLI, use that instead.
  std::string env_from_switch =
      command_line->GetSwitchValueASCII(kBraveServicesEnvironmentSwitch);
  MaybeWarnSwitchValue(kBraveServicesEnvironmentSwitch, env_from_switch);
  if (IsValidSwitchValue(env_from_switch)) {
    env_value = env_from_switch;
  }

  // If a value was supplied for this specific prefix via CLI, use that instead.
  if (!prefix.empty()) {
    std::string env_key = base::StrCat({"env-", prefix});
    env_from_switch = command_line->GetSwitchValueASCII(env_key);
    MaybeWarnSwitchValue(env_key, env_from_switch);
    if (IsValidSwitchValue(env_from_switch)) {
      env_value = env_from_switch;
    }
  }

  // Build hostname
  if (prefix.empty()) {
    return GetServicesDomainForSwitchValue(env_value);
  }

  return base::StrCat(
      {prefix, ".", GetServicesDomainForSwitchValue(env_value)});
}

GURL GetServicesOrigin(
    std::string prefix,
    ServicesEnvironment env_value_default_override,
    base::CommandLine*
        command_line /* = base::CommandLine::ForCurrentProcess() */) {
  if (!prefix.empty()) {
    std::string override_key =
        base::StrCat({kBraveServicesOverrideSwitchPrefix, prefix});
    std::string override_value =
        command_line->GetSwitchValueASCII(override_key);
    if (!override_value.empty()) {
      GURL override_url(override_value);
      if (IsAllowedOverrideOrigin(override_url)) {
        LOG(WARNING) << "Services origin was overridden with the parameter: --"
                     << override_key << " and value \"" << override_value
                     << "\"";
        return url::Origin::Create(override_url).GetURL();
      }
      LOG(ERROR) << "The switch value for --" << override_key << " is \""
                 << override_value
                 << "\" which is not a valid https URL or http localhost URL "
                    "without credentials.";
    }
  }

  return GURL(base::StrCat(
      {url::kHttpsScheme, url::kStandardSchemeSeparator,
       GetServicesDomain(prefix, env_value_default_override, command_line)}));
}

}  // namespace brave_domains
