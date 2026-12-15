/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/sponsored_content/sponsored_content_on_demand_update.h"

#include <string>

#include "base/functional/callback_helpers.h"
#include "brave/components/brave_component_updater/browser/brave_on_demand_updater.h"
#include "brave/components/brave_component_updater/browser/mock_on_demand_updater.h"
#include "components/component_updater/component_updater_service.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace sponsored_content {

namespace {
constexpr char kComponentId[] = "abcdefghijklmnopqrstuvwxyzabcdef";
}  // namespace

class SponsoredContentOnDemandUpdateTest : public testing::Test {
 protected:
  brave_component_updater::MockOnDemandUpdater on_demand_updater_;
};

TEST_F(SponsoredContentOnDemandUpdateTest, QueuesUpdateWithForegroundPriority) {
  EXPECT_CALL(
      on_demand_updater_,
      OnDemandUpdate(kComponentId,
                     component_updater::OnDemandUpdater::Priority::FOREGROUND,
                     /*callback=*/testing::_));

  QueueSponsoredContentComponentUpdate(kComponentId);
}

TEST_F(SponsoredContentOnDemandUpdateTest,
       DoesNotQueueUpdateWhenComponentUpdatesAreDisabled) {
  component_updater::OnDemandUpdater* const previous_on_demand_updater =
      brave_component_updater::BraveOnDemandUpdater::GetInstance()
          ->RegisterOnDemandUpdater(/*is_component_update_disabled=*/true,
                                    &on_demand_updater_);
  // Restores the actual previous registration on destruction, rather than
  // assuming it was `&on_demand_updater_`, so a later test in this binary
  // is unaffected even if this one fails first.
  base::ScopedClosureRunner restore_update_disabled(base::BindOnce(
      [](component_updater::OnDemandUpdater* previous_on_demand_updater) {
        brave_component_updater::BraveOnDemandUpdater::GetInstance()
            ->RegisterOnDemandUpdater(/*is_component_update_disabled=*/false,
                                      previous_on_demand_updater);
      },
      previous_on_demand_updater));

  EXPECT_CALL(on_demand_updater_,
              OnDemandUpdate(testing::An<const std::string&>(),
                             /*priority=*/testing::_,
                             /*callback=*/testing::_))
      .Times(0);

  QueueSponsoredContentComponentUpdate(kComponentId);
}

}  // namespace sponsored_content
