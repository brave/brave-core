/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_AI_CHAT_CORE_COMMON_PREF_NAMES_H_
#define BRAVE_COMPONENTS_AI_CHAT_CORE_COMMON_PREF_NAMES_H_

#include "base/component_export.h"
#include "build/build_config.h"

class PrefRegistrySimple;
class PrefService;

namespace ai_chat::prefs {

inline constexpr char kLastAcceptedDisclaimer[] =
    "brave.ai_chat.last_accepted_disclaimer";
inline constexpr char kBraveChatStorageEnabled[] =
    "brave.ai_chat.storage_enabled";
inline constexpr char kBraveChatAutocompleteProviderEnabled[] =
    "brave.ai_chat.autocomplete_provider_enabled";
inline constexpr char kBraveChatP3AChatCountWeeklyStorage[] =
    "brave.ai_chat.p3a_chat_count";
inline constexpr char kBraveChatP3AChatWithHistoryCountWeeklyStorage[] =
    "brave.ai_chat.p3a_chat_with_history_count";
inline constexpr char kBraveChatP3AChatDurationsWeeklyStorage[] =
    "brave.ai_chat.p3a_chat_durations";
inline constexpr char kBraveChatP3APromptCountWeeklyStorage[] =
    "brave.ai_chat.p3a_prompt_count";
inline constexpr char kBraveChatP3ASkillsWeeklySessionsStorage[] =
    "brave.ai_chat.p3a_skills_weekly_sessions";
inline constexpr char kBraveChatP3ASkillsExplicitSelectionStorage[] =
    "brave.ai_chat.p3a_skills_explicit_selection";
inline constexpr char kBraveChatP3ASkillsPromptCountStorage[] =
    "brave.ai_chat.p3a_skills_prompt_count";
inline constexpr char kBraveChatP3ASessionDurationWithSkillStorage[] =
    "brave.ai_chat.p3a_session_duration_with_skill";
inline constexpr char kBraveChatP3ASkillsLastEngagementTime[] =
    "brave.ai_chat.p3a_skills_last_engagement_time";
inline constexpr char kBraveChatP3ASkillsUsedStorage[] =
    "brave.ai_chat.p3a_skills_used";
// Stores Leo Premium credentials that have already been fetched from the
// SKU SDK but were not used because the chat server was unavailable.
inline constexpr char kBraveChatPremiumCredentialCache[] =
    "brave.ai_chat.premium_credential_cache";
// Per-model OHTTP key config cache. Dict keyed by model name.
inline constexpr char kAIChatObliviousHttpKeyConfigs[] =
    "brave.ai_chat.oblivious_http_key_configs";
inline constexpr char kUserDismissedPremiumPrompt[] =
    "brave.ai_chat.user_dismissed_premium_prompt";
inline constexpr char kUserDismissedStorageNotice[] =
    "brave.ai_chat.user_dismissed_storage_notice";
inline constexpr char kBraveChatP3AOmniboxOpenWeeklyStorage[] =
    "brave.ai_chat.p3a_omnibox_open";
inline constexpr char kBraveChatP3AOmniboxAutocompleteWeeklyStorage[] =
    "brave.ai_chat.p3a_omnibox_autocomplete";
inline constexpr char kBraveChatP3ALastPremiumCheck[] =
    "brave.ai_chat.p3a_last_premium_check";
inline constexpr char kBraveChatP3ALastPremiumStatus[] =
    "brave.ai_chat.p3a_last_premium_status";
inline constexpr char kBraveChatP3AFirstUsageTime[] =
    "brave.ai_chat.p3a_first_usage_time";
inline constexpr char kBraveChatP3ALastUsageTime[] =
    "brave.ai_chat.p3a_last_usage_time";
inline constexpr char kBraveChatP3AUsedSecondDay[] =
    "brave.ai_chat.p3a_used_second_day";
inline constexpr char kBraveChatP3AContextMenuUsages[] =
    "brave.ai_chat.p3a_context_menu_usages";
inline constexpr char kBraveChatP3AEntryPointUsages[] =
    "brave.ai_chat.p3a_entry_point_usages";
inline constexpr char kBraveChatP3ASidebarUsages[] =
    "brave.ai_chat.p3a_sidebar_usages";
inline constexpr char kBraveChatP3AFullPageSwitches[] =
    "brave.ai_chat.p3a_full_page_switches";
inline constexpr char kBraveChatP3ALastContextMenuUsageTime[] =
    "brave.ai_chat.p3a_last_context_menu_time";
inline constexpr char kBraveChatP3AFirstChatPromptsReported[] =
    "brave.ai_chat.p3a_first_chat_prompts_reported";
inline constexpr char kBraveChatP3AContextSourceUsages[] =
    "brave.ai_chat.p3a_context_source_usages";
inline constexpr char kBraveChatP3ARateLimitStops[] =
    "brave.ai_chat.p3a_rate_limit_stops";
inline constexpr char kBraveChatP3AContextLimits[] =
    "brave.ai_chat.p3a_context_limits";
inline constexpr char kTabFocusP3ATotalTabCount[] =
    "brave.ai_chat.p3a_tab_focus_total_tab_count";
inline constexpr char kTabFocusP3AMaxTabCount[] =
    "brave.ai_chat.p3a_tab_focus_max_tab_count";
inline constexpr char kTabFocusP3ASessionCount[] =
    "brave.ai_chat.p3a_tab_focus_session_count";
inline constexpr char kTabFocusP3ALastUsageTime[] =
    "brave.ai_chat.p3a_tab_focus_last_usage_time";
#if BUILDFLAG(IS_ANDROID)
inline constexpr char kBraveChatSubscriptionActiveAndroid[] =
    "brave.ai_chat.subscription_active_android";
inline constexpr char kBraveChatPurchaseTokenAndroid[] =
    "brave.ai_chat.purchase_token_android";
inline constexpr char kBraveChatPackageNameAndroid[] =
    "brave.ai_chat.package_name_android";
inline constexpr char kBraveChatProductIdAndroid[] =
    "brave.ai_chat.product_id_android";
inline constexpr char kBraveChatOrderIdAndroid[] =
    "brave.ai_chat.order_id_android";
inline constexpr char kBraveChatSubscriptionLinkStatusAndroid[] =
    "brave.ai_chat.subscription_link_status_android";
#endif
inline constexpr char kBraveAIChatContextMenuEnabled[] =
    "brave.ai_chat.context_menu_enabled";

// Indicates whether a toolbar button can be shown on a normal browser UI
inline constexpr char kBraveAIChatShowToolbarButton[] =
    "brave.ai_chat.show_toolbar_button";
inline constexpr char kBraveAIChatToolbarButtonOpensFullPage[] =
    "brave.ai_chat.toolbar_button_opens_full_page";

// Used to indicate whether the feature is enabled by group policy.
inline constexpr char kEnabledByPolicy[] = "brave.ai_chat.enabled_by_policy";
inline constexpr char kObseleteBraveChatAutoGenerateQuestions[] =
    "brave.ai_chat.auto_generate_questions";

inline constexpr char kBraveAIChatTabOrganizationEnabled[] =
    "brave.ai_chat.tab_organization_enabled";
inline constexpr char kBraveAIChatTabOrganizationModelKey[] =
    "brave.ai_chat.tab_organization_model_key";
// Whether tab organization may send excerpts of each tab's page text, not
// just its title and origin. Separate from the history embeddings setting:
// that one only promises on-device indexing, and opting into local search
// must not silently opt a user into uploading page content. Passages are
// only available when history embeddings is also on, since that is what
// builds the index.
inline constexpr char kBraveAIChatTabOrganizationSendPageContent[] =
    "brave.ai_chat.tab_organization_send_page_content";

// Deprecated 12/2026.
inline constexpr char kNtpInputDayZeroEnabled[] =
    "brave.ai_chat.ntp_input_day_zero_enabled";
// Suffix appended to the `newtab_v2` search source: "c" if the NTP input was
// enabled at first run, otherwise "b".
inline constexpr char kNtpInputSourceSuffix[] =
    "brave.ai_chat.ntp_input_source_suffix";

inline constexpr char kBraveAIChatUserCustomizationEnabled[] =
    "brave.ai_chat.user_customization_enabled";
inline constexpr char kBraveAIChatUserCustomizations[] =
    "brave.ai_chat.user_customizations";
inline constexpr char kBraveAIChatUserMemoryEnabled[] =
    "brave.ai_chat.user_memory_enabled";
inline constexpr char kBraveAIChatUserMemories[] =
    "brave.ai_chat.user_memories";
// Note: Pref key kept as 'smart_modes' for backward compatibility
// (feature is now called 'skills').
inline constexpr char kBraveAIChatSkills[] = "brave.ai_chat.smart_modes";
inline constexpr char kBraveAIChatOllamaFetchEnabled[] =
    "brave.ai_chat.ollama_fetch_enabled";
// Whether the assistant may create a new, empty sandboxed workspace for a
// conversation (the attach_workspace tool).
inline constexpr char kBraveAIChatWorkspaceCreationEnabled[] =
    "brave.ai_chat.workspace_creation_enabled";
// Record of the conversations the user has shared, so that they can be listed
// and deleted. OSCrypt-encrypted, then base64-encoded, because it contains the
// decryption key of each shared conversation.
inline constexpr char kBraveAIChatConversationShares[] =
    "brave.ai_chat.conversation_shares";
// The locale that the user chose for dictation in the composer, such as
// "de-DE". Empty until the user chooses one.
inline constexpr char kBraveAIChatDictationLocale[] =
    "brave.ai_chat.dictation_locale";
// Stores the time at which the remote model list was last successfully fetched
// and cached to disk. Used for TTL checks without reading the cache file.
inline constexpr char kRemoteModelsCachedAt[] =
    "brave.ai_chat.remote_models_cached_at";

COMPONENT_EXPORT(AI_CHAT_COMMON)
void RegisterProfilePrefs(PrefRegistrySimple* registry);

COMPONENT_EXPORT(AI_CHAT_COMMON)
void RegisterProfilePrefsForMigration(PrefRegistrySimple* registry);

COMPONENT_EXPORT(AI_CHAT_COMMON)
void RegisterLocalStatePrefs(PrefRegistrySimple* registry);

COMPONENT_EXPORT(AI_CHAT_COMMON)
void RegisterLocalStatePrefsForMigration(PrefRegistrySimple* registry);

COMPONENT_EXPORT(AI_CHAT_COMMON)
void MigrateObsoleteLocalStatePrefs(PrefService* local_state);

}  // namespace ai_chat::prefs

#endif  // BRAVE_COMPONENTS_AI_CHAT_CORE_COMMON_PREF_NAMES_H_
