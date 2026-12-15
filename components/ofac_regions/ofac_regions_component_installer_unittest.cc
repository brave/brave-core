// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ofac_regions/ofac_regions_component_installer.h"

#include <memory>
#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "base/version.h"
#include "brave/components/brave_component_updater/browser/mock_on_demand_updater.h"
#include "brave/components/ofac_regions/ofac_regions_constants.h"
#include "brave/components/ofac_regions/ofac_regions_service.h"
#include "components/component_updater/mock_component_updater_service.h"
#include "components/prefs/testing_pref_service.h"
#include "components/update_client/update_client.h"
#include "components/update_client/update_client_errors.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ofac_regions {

class OfacRegionsComponentInstallerTest : public testing::Test {
 public:
  void SetUp() override {
    cus_ = std::make_unique<component_updater::MockComponentUpdateService>();
    OfacRegionsService::RegisterLocalStatePrefs(local_state_.registry());
    OfacRegionsService::GetInstance()->ResetForTesting();
    OfacRegionsService::GetInstance()->Initialize(&local_state_);
    ASSERT_TRUE(component_install_dir_.CreateUniqueTempDir());
  }

  void TearDown() override {
    OfacRegionsService::GetInstance()->ResetForTesting();
  }

 protected:
  void WriteToTestFile(std::string_view contents) {
    ASSERT_TRUE(base::WriteFile(
        component_install_dir_.GetPath().AppendASCII(kOfacRegionsJsonFile),
        contents));
  }

  const base::FilePath& GetInstallDir() const {
    return component_install_dir_.GetPath();
  }

  base::test::TaskEnvironment task_environment_;
  std::unique_ptr<component_updater::MockComponentUpdateService> cus_;
  brave_component_updater::MockOnDemandUpdater on_demand_updater_;
  TestingPrefServiceSimple local_state_;
  base::ScopedTempDir component_install_dir_;
};

TEST_F(OfacRegionsComponentInstallerTest,
       RegistersOnDemandInstallForComponentId) {
  base::test::TestFuture<void> future;
  EXPECT_CALL(*cus_, RegisterComponent(testing::_))
      .Times(1)
      .WillOnce(testing::Return(true));
  EXPECT_CALL(on_demand_updater_,
              EnsureInstalled(kOfacRegionsComponentId, testing::_))
      .Times(1)
      .WillOnce([&future](const std::string&,
                          component_updater::Callback callback) {
        std::move(callback).Run(update_client::Error::NONE);
        future.SetValue();
      });

  RegisterOfacRegionsComponent(cus_.get());
  ASSERT_TRUE(future.Wait());
}

TEST_F(OfacRegionsComponentInstallerTest, NoRegisterWhenServiceIsNull) {
  EXPECT_CALL(on_demand_updater_,
              EnsureInstalled(kOfacRegionsComponentId, testing::_))
      .Times(0);

  RegisterOfacRegionsComponent(nullptr);
}

TEST_F(OfacRegionsComponentInstallerTest, VerifyInstallation) {
  OfacRegionsComponentInstallerPolicy policy;
  EXPECT_FALSE(policy.VerifyInstallation(base::DictValue(), GetInstallDir()));

  WriteToTestFile(R"json({"version": 1, "countries": ["CU"]})json");
  EXPECT_TRUE(policy.VerifyInstallation(base::DictValue(), GetInstallDir()));
}

TEST_F(OfacRegionsComponentInstallerTest, ComponentReadyUpdatesService) {
  WriteToTestFile(R"json({"version": 1, "countries": ["ZZ", "999"]})json");

  base::test::TestFuture<void> future;
  OfacRegionsComponentInstallerPolicy policy;
  policy.SetOnFileLoadedCallbackForTesting(future.GetCallback());
  policy.ComponentReady(base::Version("1.0.0"), GetInstallDir(),
                        base::DictValue());
  ASSERT_TRUE(future.Wait());

  EXPECT_TRUE(OfacRegionsService::GetInstance()->IsCountryCodeSanctioned("ZZ"));
  EXPECT_TRUE(
      OfacRegionsService::GetInstance()->IsCountryCodeSanctioned("999"));
  EXPECT_FALSE(
      OfacRegionsService::GetInstance()->IsCountryCodeSanctioned("RU"));
}

TEST_F(OfacRegionsComponentInstallerTest,
       ComponentReadyWithInvalidJsonPreservesDefaults) {
  WriteToTestFile("{bad json}");

  base::test::TestFuture<void> future;
  OfacRegionsComponentInstallerPolicy policy;
  policy.SetOnFileLoadedCallbackForTesting(future.GetCallback());
  policy.ComponentReady(base::Version("1.0.0"), GetInstallDir(),
                        base::DictValue());
  ASSERT_TRUE(future.Wait());

  EXPECT_TRUE(OfacRegionsService::GetInstance()->IsCountryCodeSanctioned("RU"));
}

}  // namespace ofac_regions
