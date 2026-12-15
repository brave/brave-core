/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ephemeral_storage/tld_ephemeral_lifetime.h"

#include <string>

#include "chrome/test/base/testing_profile.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ephemeral_storage {

class TLDEphemeralLifetimeTest : public testing::Test {
 private:
  content::BrowserTaskEnvironment task_environment_;

 protected:
  TLDEphemeralLifetimeKey MakeKey(const std::string& url) {
    return {&profile_,
            TLDEphemeralAreaKey::CreateForURL(
                GURL(url),
                content::StoragePartitionConfig::CreateDefault(&profile_))};
  }

  TestingProfile profile_;
};

TEST_F(TLDEphemeralLifetimeTest, GetOrCreateWithNullServiceReturnsNull) {
  const TLDEphemeralLifetimeKey key = MakeKey("https://a.com");

  EXPECT_FALSE(TLDEphemeralLifetime::GetOrCreate(key, nullptr));
  EXPECT_FALSE(TLDEphemeralLifetime::Get(key));
}

TEST_F(TLDEphemeralLifetimeTest, SameAreaForSiblingSubdomains) {
  const TLDEphemeralLifetimeKey key = MakeKey("https://sub1.a.com/path");

  EXPECT_EQ(key, MakeKey("https://sub2.a.com/other"));
  EXPECT_EQ(key, MakeKey("https://a.com"));
  EXPECT_EQ("a.com", key.area_key.storage_domain);
  EXPECT_EQ(url::Origin::Create(GURL("https://a.com")), key.area_key.origin);
}

TEST_F(TLDEphemeralLifetimeTest, HostsWithoutRegistrableDomain) {
  // Scheme and port are a part of the area key for such hosts.
  const TLDEphemeralLifetimeKey key = MakeKey("http://localhost:9000/path");

  EXPECT_EQ(key, MakeKey("http://localhost:9000/other"));
  EXPECT_NE(key, MakeKey("https://localhost:9000"));
  EXPECT_NE(key, MakeKey("http://localhost:9001"));
  EXPECT_EQ("http://localhost:9000", key.area_key.storage_domain);
  EXPECT_EQ(url::Origin::Create(GURL("http://localhost:9000")),
            key.area_key.origin);

  const TLDEphemeralLifetimeKey ip_key = MakeKey("http://127.0.0.1:8080/");
  EXPECT_EQ("http://127.0.0.1:8080", ip_key.area_key.storage_domain);
  EXPECT_EQ(url::Origin::Create(GURL("http://127.0.0.1:8080")),
            ip_key.area_key.origin);
}

}  // namespace ephemeral_storage
