// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_domains/service_domains.h"

#include <cstring>

#include "base/command_line.h"
#include "base/debug/debugging_buildflags.h"
#include "base/files/file_path.h"
#include "base/strings/strcat.h"
#include "brave/components/brave_domains/buildflags.h"
#include "build/build_config.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_domains {

namespace {

// Setup expected answers based on the buildflag values
constexpr char kProductionValue[] = BUILDFLAG(BRAVE_SERVICES_PRODUCTION_DOMAIN);
constexpr char kStagingValue[] = BUILDFLAG(BRAVE_SERVICES_STAGING_DOMAIN);
constexpr char kDevValue[] = BUILDFLAG(BRAVE_SERVICES_DEV_DOMAIN);

}  // namespace

TEST(BraveServiceDomains, ProductionWhenEmpty) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);

  EXPECT_EQ(
      GetServicesDomain("", brave_domains::ServicesEnvironment::PROD, &cl),
      kProductionValue);
}

TEST(BraveServiceDomains, GlobalStaging) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitchASCII("brave-services-env", "staging");

  EXPECT_EQ(
      GetServicesDomain("", brave_domains::ServicesEnvironment::PROD, &cl),
      kStagingValue);
}

TEST(BraveServiceDomains, GlobalDev) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitchASCII("brave-services-env", "dev");

  EXPECT_EQ(
      GetServicesDomain("", brave_domains::ServicesEnvironment::PROD, &cl),
      kDevValue);
}

TEST(BraveServiceDomains, PrefixOverride) {
  std::string prefix = "my.sub.domain";

  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitchASCII("brave-services-env", "dev");
  cl.AppendSwitchASCII("env-my.sub.domain", "prod");

  auto prefixed_domain =
      GetServicesDomain(prefix, brave_domains::ServicesEnvironment::PROD, &cl);

  // Prefixed domain should be production override
  EXPECT_TRUE(prefixed_domain.ends_with(kProductionValue));
  EXPECT_TRUE(prefixed_domain.starts_with(prefix));

  // All other domain retrievals should be dev
  EXPECT_EQ(
      GetServicesDomain("", brave_domains::ServicesEnvironment::PROD, &cl),
      kDevValue);

  std::string other_prefix = "another_prefix";
  auto other_prefixed_domain = GetServicesDomain(
      other_prefix, brave_domains::ServicesEnvironment::PROD, &cl);

  EXPECT_TRUE(other_prefixed_domain.ends_with(kDevValue));
  EXPECT_TRUE(other_prefixed_domain.starts_with(other_prefix));
}

TEST(BraveServiceDomains, DefaultEnvValue) {
  std::string prefix = "test_prefix";

  base::CommandLine cl(base::CommandLine::NO_PROGRAM);

  // When no default is given and no switch is supplied,
  // prod is used.
  auto result =
      GetServicesDomain(prefix, brave_domains::ServicesEnvironment::PROD, &cl);
  EXPECT_EQ(result, base::StrCat({prefix, ".", kProductionValue}));

  // When no env is present from the command line switch, the default is used
  // (unless it's an official build, in which case it's ignored).
  result =
      GetServicesDomain(prefix, brave_domains::ServicesEnvironment::DEV, &cl);
#if defined(OFFICIAL_BUILD)
  EXPECT_EQ(result, base::StrCat({prefix, ".", kProductionValue}));
#else
  EXPECT_EQ(result, base::StrCat({prefix, ".", kDevValue}));
#endif

  // When an env is present from the command line switch, the default is
  // ignored.
  cl.AppendSwitchASCII("env-test_prefix", "dev");
  result = GetServicesDomain(prefix,
                             brave_domains::ServicesEnvironment::STAGING, &cl);
  EXPECT_EQ(result, base::StrCat({prefix, ".", kDevValue}));

  // When an global env is present from the command line switch, the default is
  // ignored.
  base::CommandLine cl2(base::CommandLine::NO_PROGRAM);
  cl2.AppendSwitchASCII("brave-services-env", "dev");
  result = GetServicesDomain(prefix, brave_domains::STAGING, &cl2);
  EXPECT_EQ(result, base::StrCat({prefix, ".", kDevValue}));
}

TEST(BraveServiceDomains, OriginWithoutOverride) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);

  EXPECT_EQ(GetServicesOrigin("test_prefix",
                              brave_domains::ServicesEnvironment::PROD, &cl),
            GURL(base::StrCat({"https://test_prefix.", kProductionValue})));
}

TEST(BraveServiceDomains, OriginWithValidOverride) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitchASCII("brave-services-override-test_prefix",
                       "http://localhost:8080");

  EXPECT_EQ(GetServicesOrigin("test_prefix",
                              brave_domains::ServicesEnvironment::PROD, &cl),
            GURL("http://localhost:8080/"));
}

TEST(BraveServiceDomains, OriginOverrideAcceptsHttpsAndHttpLocalhost) {
  for (const char* value :
       {"https://example.com", "http://localhost:8080", "http://127.0.0.1:8080",
        "http://[::1]:8080", "http://foo.localhost"}) {
    SCOPED_TRACE(value);
    base::CommandLine cl(base::CommandLine::NO_PROGRAM);
    cl.AppendSwitchASCII("brave-services-override-test_prefix", value);

    EXPECT_EQ(GetServicesOrigin("test_prefix",
                                brave_domains::ServicesEnvironment::PROD, &cl),
              GURL(value).GetWithEmptyPath());
  }
}

TEST(BraveServiceDomains, OriginOverrideDropsPathQueryAndRef) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitchASCII("brave-services-override-test_prefix",
                       "https://localhost:8080/base?q=1#f");

  EXPECT_EQ(GetServicesOrigin("test_prefix",
                              brave_domains::ServicesEnvironment::PROD, &cl),
            GURL("https://localhost:8080/"));
}

TEST(BraveServiceDomains, OriginWithInvalidOverride) {
  const GURL expected(base::StrCat({"https://test_prefix.", kProductionValue}));

  for (const char* value :
       {"ftp://foo", "not a url", "http://example.com", "http://10.0.0.1",
        "https://user:pass@example.com", "https://user@example.com",
        "https://:pass@example.com", "http://user:pass@localhost:8080"}) {
    SCOPED_TRACE(value);
    base::CommandLine cl(base::CommandLine::NO_PROGRAM);
    cl.AppendSwitchASCII("brave-services-override-test_prefix", value);

    EXPECT_EQ(GetServicesOrigin("test_prefix",
                                brave_domains::ServicesEnvironment::PROD, &cl),
              expected);
  }
}

TEST(BraveServiceDomains, OriginOverrideForOtherPrefixIgnored) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitchASCII("brave-services-override-other_prefix",
                       "http://localhost:8080");

  EXPECT_EQ(GetServicesOrigin("test_prefix",
                              brave_domains::ServicesEnvironment::PROD, &cl),
            GURL(base::StrCat({"https://test_prefix.", kProductionValue})));
}

TEST(BraveServiceDomains, OriginOverrideTakesPrecedenceOverEnvSwitches) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitchASCII("brave-services-env", "dev");
  cl.AppendSwitchASCII("env-test_prefix", "staging");
  cl.AppendSwitchASCII("brave-services-override-test_prefix",
                       "http://localhost:8080");

  EXPECT_EQ(GetServicesOrigin("test_prefix",
                              brave_domains::ServicesEnvironment::PROD, &cl),
            GURL("http://localhost:8080/"));
}

// This test ensures all enum values are explicitly handled.
// If new enum values are added to ServicesEnvironment, this test will fail to
// compile, forcing developers to update the validation logic inside
// brave_domains_utils_android.cc
TEST(BraveServiceDomains, AllEnumValuesHandled) {
  // This constexpr function will cause a compile error if any enum values
  // are not handled in the switch statement.
  constexpr auto ValidateAllEnumValues = [](ServicesEnvironment env) constexpr {
    switch (env) {
      case ServicesEnvironment::DEV:
      case ServicesEnvironment::STAGING:
      case ServicesEnvironment::PROD:
        return true;
        // No default case - compiler will error if new enum values are added
    }
    return false;
  };

  // Runtime verification that all values are considered valid
  EXPECT_TRUE(ValidateAllEnumValues(ServicesEnvironment::DEV));
  EXPECT_TRUE(ValidateAllEnumValues(ServicesEnvironment::STAGING));
  EXPECT_TRUE(ValidateAllEnumValues(ServicesEnvironment::PROD));
}

}  // namespace brave_domains
