// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_shields/core/test/ad_block_unit_test_helper.h"

#include <string>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/test_future.h"
#include "brave/components/brave_shields/core/browser/ad_block_component_service_manager.h"
#include "brave/components/brave_shields/core/browser/ad_block_engine.h"
#include "brave/components/brave_shields/core/browser/ad_block_engine_wrapper.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"

namespace brave_shields {

namespace {

void RunOnDefaultEngineAndWait(AdBlockService* ad_block_service,
                               base::OnceCallback<void(AdBlockEngine&)> task) {
  base::test::TestFuture<bool> future;
  ad_block_service->AsyncCallAndReplyWithResult<bool>(
      base::BindOnce(
          [](base::OnceCallback<void(AdBlockEngine&)> task,
             AdBlockEngineWrapper* wrapper) {
            std::move(task).Run(wrapper->default_engine_for_testing());
            return true;
          },
          std::move(task)),
      future.GetCallback());
  CHECK(future.Wait());
}

}  // namespace

void SetupAdBlockServiceForTesting(AdBlockService* ad_block_service) {
  // Post the empty-catalog load instead of running it synchronously. If the
  // gates are initialized synchronously, a test that registers a filter
  // provider immediately after this call ends up with two in-flight engine
  // builds (an empty one from the gate and a rule-containing one from the
  // provider), and the service-observer Wait can race and observe the empty
  // build. Posting defers the gate init until after the caller returns, so
  // the test's provider is already registered when the gate fires — the
  // manager then issues a single engine build containing the test's rules.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](AdBlockComponentServiceManager* m) {
            m->SetFilterListCatalog({});
          },
          base::Unretained(ad_block_service->component_service_manager())));
}

void AddReplaceRuleForTesting(AdBlockService* ad_block_service,
                              std::string url_substring,
                              adblock::ReplaceRule rule) {
  RunOnDefaultEngineAndWait(
      ad_block_service,
      base::BindOnce(
          [](std::string url_substring, adblock::ReplaceRule rule,
             AdBlockEngine& engine) {
            engine.AddReplaceRuleForTesting(std::move(url_substring),
                                            std::move(rule));
          },
          std::move(url_substring), std::move(rule)));
}

void ClearReplaceRulesForTesting(AdBlockService* ad_block_service) {
  RunOnDefaultEngineAndWait(ad_block_service,
                            base::BindOnce([](AdBlockEngine& engine) {
                              engine.ClearReplaceRulesForTesting();
                            }));
}
}  // namespace brave_shields
