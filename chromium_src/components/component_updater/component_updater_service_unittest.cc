/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "components/component_updater/component_installer.h"

#include <components/component_updater/component_updater_service_unittest.cc>

namespace component_updater {

namespace {

constexpr char kBraveTestId[] = "abagagagagagagagagagagagagagagag";

}  // namespace

// Covers our `EnsureInstalled()` and multi-id `OnDemandUpdate()`, which must
// wait for the partial-download purge posted by `UnregisterComponent()`.
class CrxUpdateServiceBravePurgeBarrierTest : public ComponentUpdaterTest {
 public:
  void SetUp() override {
    ASSERT_TRUE(cache_dir_.CreateUniqueTempDir());
    configurator()->SetDownloadCacheRoot(cache_dir_.GetPath());
    EXPECT_CALL(scheduler(), Schedule(_, _, _))
        .Times(AnyNumber())
        .WillRepeatedly(Return());
    EXPECT_CALL(scheduler(), Stop()).Times(AnyNumber());
    EXPECT_CALL(update_client(), Stop()).Times(AnyNumber());
    EXPECT_CALL(update_client(), IsUpdating(_))
        .Times(AnyNumber())
        .WillRepeatedly(Return(false));
    installer_ = base::MakeRefCounted<MockInstaller>();
    EXPECT_CALL(*installer_, Uninstall())
        .Times(AnyNumber())
        .WillRepeatedly(Return(true));
  }

 protected:
  CrxUpdateService& service() {
    return static_cast<CrxUpdateService&>(component_updater());
  }

  base::FilePath AppDir() const {
    return update_client::GetPartialDownloadAppDir(cache_dir_.GetPath(),
                                                   kBraveTestId);
  }

  // Leaves a partial download behind, then unregisters and registers the
  // component again, so a purge of the partial download is pending.
  void UnregisterAndReregister() {
    const ComponentRegistration registration = {
        .app_id = kBraveTestId,
        .public_key_hash = base::ToVector(update_client::abag_hash),
        .version = base::Version(kNullVersion),
        .installer = installer_};
    ASSERT_TRUE(component_updater().RegisterComponent(registration));
    const base::FilePath part_file = AppDir().AppendASCII("hash").Append(
        update_client::kPartialPayloadFileName);
    ASSERT_TRUE(base::CreateDirectory(part_file.DirName()));
    ASSERT_TRUE(base::WriteFile(part_file, "partial"));
    ASSERT_TRUE(component_updater().UnregisterComponent(kBraveTestId));
    ASSERT_TRUE(component_updater().RegisterComponent(registration));
  }

  base::ScopedTempDir cache_dir_;
  scoped_refptr<MockInstaller> installer_;
};

TEST_F(CrxUpdateServiceBravePurgeBarrierTest, EnsureInstalledWaitsForPurge) {
  UnregisterAndReregister();

  bool partial_existed_at_install = true;
  EXPECT_CALL(update_client(), Install(kBraveTestId, _, _, _))
      .WillOnce([&](const std::string&, UpdateClient::CrxDataCallback,
                    UpdateClient::CrxStateChangeCallback,
                    update_client::Callback callback) {
        partial_existed_at_install = base::PathExists(AppDir());
        std::move(callback).Run(update_client::Error::NONE);
        return base::DoNothing();
      });

  base::test::TestFuture<update_client::Error> result;
  service().EnsureInstalled(kBraveTestId, result.GetCallback());

  EXPECT_EQ(update_client::Error::NONE, result.Get());
  EXPECT_FALSE(partial_existed_at_install);
}

TEST_F(CrxUpdateServiceBravePurgeBarrierTest, EnsureInstalledCanceledByStop) {
  UnregisterAndReregister();
  EXPECT_CALL(update_client(), Install(_, _, _, _)).Times(0);

  base::test::TestFuture<update_client::Error> result;
  service().EnsureInstalled(kBraveTestId, result.GetCallback());
  component_updater().Stop();

  EXPECT_EQ(update_client::Error::UPDATE_CANCELED, result.Get());
}

TEST_F(CrxUpdateServiceBravePurgeBarrierTest,
       EnsureInstalledFailsIfUnregisteredWhileWaiting) {
  UnregisterAndReregister();
  EXPECT_CALL(update_client(), Install(_, _, _, _)).Times(0);

  base::test::TestFuture<update_client::Error> result;
  service().EnsureInstalled(kBraveTestId, result.GetCallback());
  ASSERT_TRUE(component_updater().UnregisterComponent(kBraveTestId));

  EXPECT_EQ(update_client::Error::INVALID_ARGUMENT, result.Get());
}

TEST_F(CrxUpdateServiceBravePurgeBarrierTest,
       MultiIdOnDemandUpdateWaitsForPurge) {
  UnregisterAndReregister();

  bool partial_existed_at_update = true;
  EXPECT_CALL(update_client(), Update(ElementsAre(kBraveTestId), _, _,
                                      /*is_foreground=*/true, _))
      .WillOnce([&](const std::vector<std::string>&,
                    UpdateClient::CrxDataCallback,
                    UpdateClient::CrxStateChangeCallback, bool,
                    update_client::Callback callback) {
        partial_existed_at_update = base::PathExists(AppDir());
        std::move(callback).Run(update_client::Error::NONE);
      });

  base::test::TestFuture<update_client::Error> result;
  service().OnDemandUpdate(std::vector<std::string>{kBraveTestId},
                           OnDemandUpdater::Priority::FOREGROUND,
                           result.GetCallback());

  EXPECT_EQ(update_client::Error::NONE, result.Get());
  EXPECT_FALSE(partial_existed_at_update);
}

TEST_F(CrxUpdateServiceBravePurgeBarrierTest,
       MultiIdOnDemandUpdateCanceledByStop) {
  UnregisterAndReregister();
  EXPECT_CALL(update_client(), Update(_, _, _, _, _)).Times(0);

  base::test::TestFuture<update_client::Error> result;
  service().OnDemandUpdate(std::vector<std::string>{kBraveTestId},
                           OnDemandUpdater::Priority::FOREGROUND,
                           result.GetCallback());
  component_updater().Stop();

  EXPECT_EQ(update_client::Error::UPDATE_CANCELED, result.Get());
}

}  // namespace component_updater
