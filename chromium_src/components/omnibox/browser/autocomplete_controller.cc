/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "components/omnibox/browser/autocomplete_controller.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <vector>

#include "base/check.h"
#include "base/memory/scoped_refptr.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_search_conversion/utils.h"
#include "brave/components/commander/common/buildflags/buildflags.h"
#include "brave/components/local_ai/buildflags/buildflags.h"
#include "brave/components/omnibox/browser/brave_bookmark_provider.h"
#include "brave/components/omnibox/browser/brave_history_quick_provider.h"
#include "brave/components/omnibox/browser/brave_history_url_provider.h"
#include "brave/components/omnibox/browser/brave_local_history_zero_suggest_provider.h"
#include "brave/components/omnibox/browser/brave_on_device_head_provider.h"
#include "brave/components/omnibox/browser/brave_search_provider.h"
#include "brave/components/omnibox/browser/brave_shortcuts_provider.h"
#include "brave/components/omnibox/browser/promotion_provider.h"
#include "brave/components/omnibox/browser/promotion_utils.h"
#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/calculator_provider.h"
#include "components/omnibox/browser/clipboard_provider.h"
#include "components/omnibox/browser/history_cluster_provider.h"
#include "components/omnibox/browser/history_fuzzy_provider.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "components/search_engines/template_url_starter_pack_data.h"

#if BUILDFLAG(ENABLE_LOCAL_AI)
#include "brave/components/omnibox/browser/brave_history_embeddings_provider.h"
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/omnibox/browser/leo_provider.h"
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

#if BUILDFLAG(ENABLE_COMMANDER)
#include "brave/components/commander/common/buildflags/buildflags.h"
#include "brave/components/commander/common/constants.h"
#include "brave/components/commander/common/features.h"
#include "brave/components/omnibox/browser/commander_provider.h"
#endif

using brave_search_conversion::IsBraveSearchConversionFeatureEnabled;

namespace {
// If this input has triggered the commander then only show commander results.
void MaybeShowCommands(AutocompleteResult* result,
                       const AutocompleteInput& input) {
#if BUILDFLAG(ENABLE_COMMANDER)
  // If this input isn't a command, return and don't do any work.
  if (!base::FeatureList::IsEnabled(features::kBraveCommander) ||
      !input.text().starts_with(commander::kCommandPrefix)) {
    return;
  }

  // At this point all commands are moved to the top, and everything else is
  // discarded.
  result->RemoveAllMatchesNotOfType(
      AutocompleteProvider::Type::kBraveCommander);
#endif
}

void MaybeAddCommanderProvider(AutocompleteController::Providers& providers,
                               AutocompleteController* controller) {
#if BUILDFLAG(ENABLE_COMMANDER)
  if (base::FeatureList::IsEnabled(features::kBraveCommander)) {
    providers.push_back(base::MakeRefCounted<commander::CommanderProvider>(
        controller->autocomplete_provider_client(), controller));
  }
#endif
}

void MaybeAddHistoryEmbeddingsProvider(
    AutocompleteController::Providers& providers,
    AutocompleteController* controller) {
#if BUILDFLAG(ENABLE_LOCAL_AI)
  auto* provider_client = controller->autocomplete_provider_client();
  if (provider_client->GetBraveHistoryEmbeddingsSearch()) {
    providers.push_back(base::MakeRefCounted<BraveHistoryEmbeddingsProvider>(
        provider_client, controller));
  }
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)
}

// Runs Brave's semantic history search only in the @history scope. Returns
// nullopt for every other provider, which leaves the decision to upstream.
std::optional<bool> BraveShouldRunProvider(
    const AutocompleteProvider* provider,
    const AutocompleteInput& input,
    TemplateURLService* template_url_service,
    bool is_off_the_record) {
  if (!provider ||
      provider->type() != AutocompleteProvider::Type::kHistoryEmbeddings) {
    return std::nullopt;
  }
  if (!input.in_keyword_mode()) {
    return false;
  }
  AutocompleteInput keyword_input = input;
  const TemplateURL* keyword_turl =
      AutocompleteInput::GetSubstitutingTemplateURLForInput(
          template_url_service, &keyword_input, is_off_the_record);
  return keyword_turl &&
         keyword_turl->starter_pack_id() ==
             template_url_starter_pack_data::StarterPackId::kHistory;
}

#if BUILDFLAG(ENABLE_AI_CHAT)
void MaybeAddLeoProvider(AutocompleteController::Providers& providers,
                         AutocompleteController* controller) {
  auto* provider_client = controller->autocomplete_provider_client();
  // TestOmniboxClient has null prefs getter
  auto* prefs = provider_client->GetPrefs();
  if (prefs && ai_chat::IsAIChatEnabled(prefs) &&
      !provider_client->IsOffTheRecord()) {
    providers.push_back(base::MakeRefCounted<LeoProvider>(provider_client));
  }
}
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

}  // namespace

#if BUILDFLAG(ENABLE_AI_CHAT)
namespace ai_chat {

void MaybeShowLeoMatch(AutocompleteResult* result) {
  DCHECK(result);

  // If we're not in AI first mode, regardless of the relevance score, we want
  // to show the Leo match at the bottom. But could be followed by Brave Search
  // promotion.
  if (!ai_chat::features::IsAIChatFirstEnabled()) {
    result->MoveMatchToBeLast(&LeoProvider::IsMatchFromLeoProvider);
  }
}

}  // namespace ai_chat
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

#define SearchProvider BraveSearchProvider
#define HistoryQuickProvider BraveHistoryQuickProvider
#define HistoryURLProvider BraveHistoryURLProvider
#define LocalHistoryZeroSuggestProvider BraveLocalHistoryZeroSuggestProvider
#define BookmarkProvider BraveBookmarkProvider
#define ShortcutsProvider BraveShortcutsProvider
#define OnDeviceHeadProvider BraveOnDeviceHeadProvider
#define BRAVE_AUTOCOMPLETE_CONTROLLER_AUTOCOMPLETE_CONTROLLER          \
  MaybeAddCommanderProvider(providers_, this);                         \
  MaybeAddHistoryEmbeddingsProvider(providers_, this);                 \
  IF_BUILDFLAG(ENABLE_AI_CHAT, MaybeAddLeoProvider(providers_, this);) \
  if (IsBraveSearchConversionFeatureEnabled() &&                       \
      !provider_client_->IsOffTheRecord())                             \
    providers_.push_back(new PromotionProvider(provider_client_.get()));

// This sort should be done right after AutocompleteResult::SortAndCull() in
// the AutocompleteController::SortCullAndAnnotateResult() to make our sorting
// run last but before notifying.
#define BRAVE_AUTOCOMPLETE_CONTROLLER_UPDATE_RESULT                            \
  IF_BUILDFLAG(ENABLE_AI_CHAT, ai_chat::MaybeShowLeoMatch(&internal_result_);) \
  SortBraveSearchPromotionMatch(&internal_result_);                            \
  MaybeShowCommands(&internal_result_, input_);

#include <components/omnibox/browser/autocomplete_controller.cc>

#undef BRAVE_AUTOCOMPLETE_CONTROLLER_UPDATE_RESULT
#undef BRAVE_AUTOCOMPLETE_CONTROLLER_AUTOCOMPLETE_CONTROLLER
#undef OnDeviceHeadProvider
#undef ShortcutsProvider
#undef BookmarkProvider
#undef LocalHistoryZeroSuggestProvider
#undef HistoryURLProvider
#undef HistoryQuickProvider
#undef SearchProvider
