/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_CONSTANTS_H_
#define BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_CONSTANTS_H_

#include <stddef.h>

#include <cstdint>
#include <string_view>
#include <vector>

#include "base/containers/fixed_flat_map.h"
#include "base/containers/fixed_flat_set.h"
#include "base/containers/span.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "ui/base/webui/web_ui_util.h"

namespace ai_chat {

base::span<const webui::LocalizedString> GetLocalizedStrings();
std::vector<mojom::ActionGroupPtr> GetActionMenuList();

// The most a streamed Leo or BYOM response may be. At about 200 bytes per
// streamed token, this is well above any model's output limit.
inline constexpr size_t kMaxStreamedResponseBytes = 64 * 1024 * 1024;

// Serialized into the `brave_capability` request field. Any capability a
// conversation can enable needs an entry, or CreateJSONRequestBody CHECKs.
inline constexpr auto kCapabilityStringMap =
    base::MakeFixedFlatMap<mojom::ConversationCapability, std::string_view>(
        {{mojom::ConversationCapability::CONTENT_AGENT, "content_agent"},
         {mojom::ConversationCapability::DEEP_RESEARCH, "deep_research"},
         {mojom::ConversationCapability::MATH_ML, "math_ml"},
         {mojom::ConversationCapability::WORKSPACES, "workspaces"}});

// Hints about how the server should handle a request - these are intended to
// let the server know what the client can do. For example, when we send the
// math_ml capability the server can modify the system prompt so models know
// they can output math-ml.
inline constexpr auto kServerHintCapabilities =
    base::MakeFixedFlatSet<mojom::ConversationCapability>(
        {mojom::ConversationCapability::DEEP_RESEARCH,
         mojom::ConversationCapability::MATH_ML,
         mojom::ConversationCapability::WORKSPACES});

inline constexpr char kLeoModelSupportUrl[] =
    "https://support.brave.app/hc/en-us/articles/26727364100493-"
    "What-are-the-differences-between-Leo-s-AI-Models";

inline constexpr char kLeoGoPremiumUrl[] =
    "https://account.brave.com/account/?intent=checkout&product=leo";

inline constexpr char kTabOrganizationLearnMoreUrl[] =
    "https://support.brave.app/hc/en-us/articles/"
    "35200007195917-How-to-use-Tab-Focus-Mode";

inline constexpr char kLeoRefreshPremiumSessionUrl[] =
    "https://account.brave.com/?intent=recover&product=leo";

inline constexpr char kLeoStorageSupportUrl[] =
    "https://support.brave.app/hc/en-us/articles/"
    "32663367857549-How-do-I-use-Chat-History-in-Brave-Leo";

inline constexpr char kLeoBraveSearchSupportUrl[] =
    "https://support.brave.app/hc/en-us/articles/"
    "27586048343309-How-does-Leo-get-current-information";

inline constexpr char kBraveAIChatCustomizationSubPage[] =
    "leo-ai/customization";

// Upon registering a custom model, users have the ability to explicitly
// provide a context size (in tokens). When present, we'll use this value to
// determine the max associated content length (in chars). We will assume 4
// chars per token. When no context size has been provided, we will default to a
// conservative 4k tokens based on common models like Phi 3 Mini and Llama 2
// (both have 4k token context limits).
inline constexpr size_t kDefaultCharsPerToken = 4;
inline constexpr float kMaxContentLengthThreshold = 0.6f;
inline constexpr size_t kReservedTokensForPrompt = 300;
inline constexpr size_t kReservedTokensForMaxNewTokens = 400;

// Maximum characters per content for title generation to avoid overly long
// context.
inline constexpr uint32_t kMaxContextCharsForTitleGeneration = 1200u;
inline constexpr uint32_t kMaxTitleLength = 100u;

// Tab organization constants
// Maximum number of tabs to process in a single chunk for tab organization
// operations (GetSuggestedTopics, GetFocusTabs).
inline constexpr size_t kTabListChunkSize = 75;

// Page excerpts sent alongside each tab so the model can infer a topic from
// content rather than the title alone. Small because a request carries up to
// `kTabListChunkSize` tabs.
inline constexpr size_t kMaxPassagesPerTab = 2;
inline constexpr size_t kMaxPassageBytes = 256;
// Bounds the page excerpts one tab list carries when it isn't sent in chunks,
// at what a single `kTabListChunkSize` chunk can carry.
inline constexpr size_t kMaxPassageBytesPerTabList =
    kTabListChunkSize * kMaxPassagesPerTab * kMaxPassageBytes;

// Model name to send to the server for Claude Haiku model.
inline constexpr char kClaudeHaikuModelName[] = "claude-3-haiku";
// Model name to send to the server for Claude Sonnet model.
inline constexpr char kClaudeSonnetModelName[] = "claude-3-sonnet";

inline constexpr char kBraveNearVerifiedHeader[] = "brave-near-verified";

}  // namespace ai_chat

#endif  // BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_CONSTANTS_H_
