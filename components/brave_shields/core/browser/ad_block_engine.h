// Copyright (c) 2021 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_BROWSER_AD_BLOCK_ENGINE_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_BROWSER_AD_BLOCK_ENGINE_H_

#include <stdint.h>

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/sequence_checker.h"
#include "base/values.h"
#include "brave/components/brave_component_updater/browser/dat_file_util.h"
#include "brave/components/brave_shields/core/browser/ad_block_replace_rule.h"
#include "brave/components/brave_shields/core/browser/ad_block_request_type.h"
#include "brave/components/brave_shields/core/common/adblock/rs/src/lib.rs.h"
#include "third_party/rust/cxx/v1/cxx.h"
#include "url/gurl.h"
#include "url/origin.h"

using brave_component_updater::DATFileDataBuffer;

class AdBlockServiceTest;
class BraveAdBlockTPNetworkDelegateHelperTest;
class EphemeralStorage1pDomainBlockBrowserTest;
class PerfPredictorTabHelperTest;

namespace brave_shields {

// Service managing an adblock engine.
class AdBlockEngine {
 public:
  explicit AdBlockEngine(bool is_default_engine);
  AdBlockEngine(const AdBlockEngine&) = delete;
  AdBlockEngine& operator=(const AdBlockEngine&) = delete;
  ~AdBlockEngine();

  adblock::BlockerResult ShouldStartRequest(
      const GURL& url,
      AdBlockRequestType request_type,
      const url::Origin& request_initiator,
      const std::string& method,
      bool previously_matched_rule,
      bool previously_matched_exception,
      bool previously_matched_important);
  std::optional<std::string> GetCspDirectives(
      const GURL& url,
      AdBlockRequestType request_type,
      const url::Origin& first_party_origin,
      const std::string& method);
  // Returns the `$replace` rules that apply to the request, empty if there are
  // none.
  std::vector<adblock::ReplaceRule> GetReplaceRules(
      const GURL& url,
      AdBlockRequestType request_type,
      const url::Origin& first_party_origin,
      const std::string& method);
  void UseResources(const adblock::BraveCoreResourceStorage& storage);

  base::DictValue GetDebugInfo();
  void DiscardRegex(uint64_t regex_id);
  void SetupDiscardPolicy(const adblock::RegexManagerDiscardPolicy& policy);

  base::DictValue UrlCosmeticResources(const std::string& url);
  base::ListValue HiddenClassIdSelectors(
      const std::vector<std::string>& classes,
      const std::vector<std::string>& ids,
      const std::vector<std::string>& exceptions);

  bool Load(bool deserialize,
            const DATFileDataBuffer& dat_buf,
            const adblock::BraveCoreResourceStorage& storage);
  bool Load(rust::Box<adblock::FilterSet> filter_set,
            const adblock::BraveCoreResourceStorage& storage);

  DATFileDataBuffer Serialize();

  // The Rust engine can't parse `$replace` rules yet, so GetReplaceRules()
  // returns |rule| for the URLs containing |url_substring| and nothing else.
  void AddReplaceRuleForTesting(std::string url_substring,
                                adblock::ReplaceRule rule);
  void ClearReplaceRulesForTesting();

 protected:
  void AddKnownTagsToAdBlockInstance();
  void UpdateAdBlockClient(rust::Box<adblock::Engine> ad_block_client,
                           const adblock::BraveCoreResourceStorage& storage);

  bool OnFilterSetLoaded(rust::Box<adblock::FilterSet> filter_set,
                         const adblock::BraveCoreResourceStorage& storage);
  bool OnListSourceLoaded(const DATFileDataBuffer& filters,
                          const adblock::BraveCoreResourceStorage& storage);
  bool OnDATLoaded(const DATFileDataBuffer& dat_buf,
                   const adblock::BraveCoreResourceStorage& storage);

  rust::Box<adblock::Engine> ad_block_client_
      GUARDED_BY_CONTEXT(sequence_checker_);

 private:
  friend class ::AdBlockServiceTest;
  friend class ::BraveAdBlockTPNetworkDelegateHelperTest;
  friend class ::EphemeralStorage1pDomainBlockBrowserTest;
  friend class ::PerfPredictorTabHelperTest;

  std::optional<adblock::RegexManagerDiscardPolicy> regex_discard_policy_
      GUARDED_BY_CONTEXT(sequence_checker_);

  bool is_default_engine_;

  std::vector<std::pair<std::string, adblock::ReplaceRule>>
      replace_rules_for_testing_ GUARDED_BY_CONTEXT(sequence_checker_);

  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_BROWSER_AD_BLOCK_ENGINE_H_
