/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <cstdint>

#include "base/files/file_path.h"
#include "base/functional/callback_helpers.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "base/version.h"
#include "brave/components/sponsored_content/sponsored_content_component_installer.h"
#include "brave/components/sponsored_content/sponsored_content_component_public_keys.h"
#include "components/crx_file/id_util.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace sponsored_content {

namespace {

constexpr char kComponentName[] = "Sponsored Content (US)";

}  // namespace

class SponsoredContentComponentInstallerPolicyTest : public testing::Test {
 protected:
  ComponentPublicKeySHA256 component_public_key_sha256_ =
      *MaybeGetComponentPublicKeySHA256("US");
};

TEST_F(SponsoredContentComponentInstallerPolicyTest, ReturnsGivenName) {
  SponsoredContentComponentInstallerPolicy policy(
      component_public_key_sha256_, kComponentName, base::DoNothing());

  EXPECT_EQ(kComponentName, policy.GetName());
}

TEST_F(SponsoredContentComponentInstallerPolicyTest, ReturnsGivenHash) {
  SponsoredContentComponentInstallerPolicy policy(
      component_public_key_sha256_, kComponentName, base::DoNothing());

  std::vector<uint8_t> hash;
  policy.GetHash(&hash);

  EXPECT_THAT(hash, testing::ElementsAreArray(component_public_key_sha256_));
}

TEST_F(SponsoredContentComponentInstallerPolicyTest,
       RelativeInstallDirMatchesCrxIdForHash) {
  SponsoredContentComponentInstallerPolicy policy(
      component_public_key_sha256_, kComponentName, base::DoNothing());

  EXPECT_EQ(
      base::FilePath::FromUTF8Unsafe(
          crx_file::id_util::GenerateIdFromHash(component_public_key_sha256_)),
      policy.GetRelativeInstallDir());
}

TEST_F(SponsoredContentComponentInstallerPolicyTest,
       ComponentReadyRunsCallbackWithInstalledPath) {
  base::test::TestFuture<base::FilePath> test_future;
  SponsoredContentComponentInstallerPolicy policy(
      component_public_key_sha256_, kComponentName,
      test_future.GetRepeatingCallback<const base::FilePath&>());

  const base::FilePath installed_dir =
      base::FilePath::FromUTF8Unsafe("installed_dir");
  policy.ComponentReady(base::Version("1.0.0"), installed_dir,
                        base::DictValue());

  EXPECT_EQ(installed_dir, test_future.Get());
}

}  // namespace sponsored_content
