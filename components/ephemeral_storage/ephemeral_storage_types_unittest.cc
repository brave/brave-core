/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ephemeral_storage/ephemeral_storage_types.h"

#include <array>

#include "content/public/browser/storage_partition_config.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_browser_context.h"
#include "net/base/url_util.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ephemeral_storage {

class TLDEphemeralAreaKeyTest : public testing::Test {
 protected:
  TLDEphemeralAreaKey MakeKey(const GURL& url) {
    return TLDEphemeralAreaKey::CreateForURL(
        url, content::StoragePartitionConfig::CreateDefault(&browser_context_));
  }

 private:
  // TestBrowserContext requires the UI thread.
  content::BrowserTaskEnvironment task_environment_;
  content::TestBrowserContext browser_context_;
};

TEST_F(TLDEphemeralAreaKeyTest, StorageDomain) {
  EXPECT_EQ("a.com", MakeKey(GURL("https://sub.a.com/path?q")).storage_domain);
  EXPECT_EQ("http://localhost:9000",
            MakeKey(GURL("http://localhost:9000/path")).storage_domain);
  EXPECT_EQ("https://127.0.0.1",
            MakeKey(GURL("https://127.0.0.1/path")).storage_domain);
}

// Every origin addressing an area must resolve back to the same storage
// domain. Prepending a scheme to the storage domain does not hold this, as it
// is already a serialized origin for hosts without a registrable domain.
TEST_F(TLDEphemeralAreaKeyTest, AreaOriginsResolveToStorageDomain) {
  constexpr auto kURLs = std::to_array<const char*>({
      "https://a.com",
      "http://sub.a.com/path?q",
      "http://localhost",
      "http://localhost:9000/path",
      "https://127.0.0.1:8080",
      "http://[::1]:9000",
      "https://brave.onion/",
      "file:///tmp/test.html",
  });

  for (const char* spec : kURLs) {
    SCOPED_TRACE(spec);
    const auto key = MakeKey(GURL(spec));
    ASSERT_TRUE(key.origin);
    EXPECT_EQ(key.storage_domain,
              net::URLToEphemeralStorageDomain(key.origin->GetURL()));

    const auto area_origins = key.GetAreaOrigins();
    EXPECT_FALSE(area_origins.empty());
    for (const auto& origin : area_origins) {
      EXPECT_EQ(key.storage_domain,
                net::URLToEphemeralStorageDomain(origin.GetURL()));
    }
  }
}

TEST_F(TLDEphemeralAreaKeyTest, OpaqueOriginHasNoArea) {
  for (const char* spec : {"about:blank", "data:text/html,<p>", ""}) {
    SCOPED_TRACE(spec);
    const auto key = MakeKey(GURL(spec));
    EXPECT_FALSE(key.origin);
    EXPECT_TRUE(key.GetAreaOrigins().empty());
  }
}

TEST_F(TLDEphemeralAreaKeyTest, SchemeAndPortKeyAreasWithoutDomainOnly) {
  // All schemes and subdomains of a registrable domain share an area.
  EXPECT_EQ(MakeKey(GURL("https://sub.a.com")), MakeKey(GURL("http://a.com")));
  EXPECT_EQ(2u, MakeKey(GURL("https://a.com")).GetAreaOrigins().size());

  // Without a registrable domain the area is a single origin.
  EXPECT_NE(MakeKey(GURL("http://localhost:9000")),
            MakeKey(GURL("https://localhost:9000")));
  EXPECT_NE(MakeKey(GURL("http://localhost:9000")),
            MakeKey(GURL("http://localhost:9001")));
  EXPECT_EQ(1u, MakeKey(GURL("http://localhost:9000")).GetAreaOrigins().size());
}

}  // namespace ephemeral_storage
