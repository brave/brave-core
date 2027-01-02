// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_TEST_AD_BLOCK_UNIT_TEST_HELPER_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_TEST_AD_BLOCK_UNIT_TEST_HELPER_H_

#include <string>

#include "brave/components/brave_shields/core/browser/ad_block_replace_rule.h"

namespace brave_shields {

class AdBlockService;

// Simulates an empty filter list catalog load, which unblocks the component
// provider gates that guard initial filter set loading. Tests that do not
// install the real catalog component must call this before any filter set
// loading is expected to succeed.
void SetupAdBlockServiceForTesting(AdBlockService* ad_block_service);

// Makes the default engine return |rule| from GetReplaceRules() for the URLs
// containing |url_substring|. It blocks until the rule is added, so it applies
// to every request that is made after this call. The current sequence must
// have a default task runner, e.g. a TaskEnvironment or a browser test.
void AddReplaceRuleForTesting(AdBlockService* ad_block_service,
                              std::string url_substring,
                              adblock::ReplaceRule rule);

// Removes the rules added with AddReplaceRuleForTesting(). It blocks until they
// are removed.
void ClearReplaceRulesForTesting(AdBlockService* ad_block_service);

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_TEST_AD_BLOCK_UNIT_TEST_HELPER_H_
