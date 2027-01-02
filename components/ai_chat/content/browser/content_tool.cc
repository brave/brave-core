// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ai_chat/content/browser/content_tool.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "absl/strings/ascii.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "brave/components/ai_chat/core/browser/tools/tool_utils.h"
#include "brave/components/ai_chat/core/common/mojom/page_content_extractor.mojom.h"
#include "components/grit/brave_components_strings.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/common/url_constants.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "services/service_manager/public/cpp/interface_provider.h"
#include "third_party/blink/public/mojom/content_extraction/script_tools.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ai_chat {

namespace {

// A tool registered without natural language properties has no description.
std::string_view GetDescription(const blink::mojom::ScriptTool& script_tool) {
  if (!script_tool.natural_language_properties) {
    return {};
  }
  return script_tool.natural_language_properties->description;
}

// Reduces `text` to an allowlist of `[0-9A-Za-z/_-.:]`, dropping every other
// character (including all whitespace), then backslash-escapes the punctuation
// that survives. Used for site-controlled values (e.g. WebMCP tool names and
// hosts) shown in the permission prompt, so a site cannot inject markdown
// formatting, a link, or extra prompt lines into the challenge text.
std::string EscapeMarkdown(std::string_view text) {
  std::string escaped;
  escaped.reserve(text.size());
  for (char c : text) {
    // Ignore whitespace characters in our escaping.
    if (absl::ascii_isspace(c)) {
      continue;
    }

    // Only certain characters are allowed so as to avoid markdown injection.
    if (!absl::ascii_isalnum(c) && c != '/' && c != '_' && c != '-' &&
        c != '.' && c != ':') {
      continue;
    }

    if (absl::ascii_ispunct(c)) {
      escaped.push_back('\\');
    }
    escaped.push_back(c);
  }
  return escaped;
}

}  // namespace

std::vector<std::unique_ptr<Tool>> CreateContentToolsForFrame(
    content::RenderFrameHost& rfh,
    bool requires_permission) {
  std::vector<std::unique_ptr<Tool>> tools;
  for (const auto& script_tool : rfh.GetScriptToolsForHostedAgents()) {
    CHECK(script_tool->natural_language_properties);
    const auto& annotations =
        script_tool->natural_language_properties->annotations;
    if (annotations &&
        annotations->audience == blink::mojom::ToolAudience::kDeveloper) {
      continue;
    }
    tools.push_back(std::make_unique<ContentTool>(
        *script_tool, rfh.GetWeakDocumentPtr(), requires_permission));
  }
  return tools;
}

ContentTool::ContentTool(const blink::mojom::ScriptTool& script_tool,
                         content::WeakDocumentPtr rfh,
                         bool requires_permission)
    : requires_permission_(requires_permission),
      rfh_(std::move(rfh)),
      internal_tool_name_(script_tool.name),
      internal_tool_description_(GetDescription(script_tool)) {
  const GURL& url = rfh_.AsRenderFrameHostIfValid()->GetLastCommittedURL();

  if (url.SchemeIs(content::kChromeUIUntrustedScheme)) {
    // First-party WebUI (e.g. the Leo workspace page at
    // chrome-untrusted://<uuid>.leo-workspace) that registers tools via WebMCP.
    // These are system-owned, so surface the tool's own name and description
    // verbatim: no host prefix (the page is unique and controls its names) and
    // no "website-provided" framing.
    name_ = script_tool.name;
    description_ = GetDescription(script_tool);
  } else {
    // Name of the ContentTool is {host}_tool_name. Only the host is used (not
    // the full path) to keep the name within Bedrock's 64-char tool-name limit.
    name_ = base::StrCat({"web_", url.host(), "_", script_tool.name});

    // We add some additional information to the description of the content tool
    // to make it obvious the tool is coming from a website.
    description_ = base::StrCat(
        {"Website-provided tool for the current page at ", url.spec(), ".",
         "Name: ", script_tool.name, ".",
         "Website-provided description: ", GetDescription(script_tool), ".",
         "Only use this tool when it is relevant to the user's request on this "
         "page."});
  }

  // Toolnames only allow alphanumeric characters and underscores.
  std::replace_if(
      name_.begin(), name_.end(),
      [](char c) { return !absl::ascii_isalnum(c) && c != '_'; }, '_');

  if (!script_tool.natural_language_properties ||
      !script_tool.natural_language_properties->input_schema) {
    return;
  }
  auto schema = base::JSONReader::ReadDict(
      *script_tool.natural_language_properties->input_schema,
      base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  if (!schema) {
    return;
  }
  if (auto* props = schema->FindDict("properties")) {
    input_properties_ = props->Clone();
  }
  if (auto* required = schema->FindList("required")) {
    for (const auto& item : *required) {
      if (item.is_string()) {
        required_properties_.push_back(item.GetString());
      }
    }
  }
}

ContentTool::~ContentTool() = default;

std::string_view ContentTool::Name() const {
  return name_;
}

std::string_view ContentTool::Description() const {
  return description_;
}

std::string_view ContentTool::DisplayName() const {
  return internal_tool_name_;
}

std::string_view ContentTool::DisplayDescription() const {
  return internal_tool_description_;
}

std::optional<base::DictValue> ContentTool::InputProperties() const {
  if (!input_properties_) {
    return std::nullopt;
  }
  return input_properties_->Clone();
}

std::optional<std::vector<std::string>> ContentTool::RequiredProperties()
    const {
  if (required_properties_.empty()) {
    return std::nullopt;
  }
  return required_properties_;
}

std::variant<bool, mojom::PermissionChallengePtr>
ContentTool::RequiresUserInteractionBeforeHandling(
    const mojom::ToolUseEvent& tool_use) const {
  if (!requires_permission_ ||
      user_permission_strategy_ == mojom::ToolPermission::kAllowSession ||
      granted_tool_use_id_ == tool_use.id) {
    return false;
  }

  auto challenge = mojom::PermissionChallenge::New();
  // Only set on the challenges this tool raises itself, so a server alignment
  // check on the same tool call keeps the default "Security warning" heading.
  challenge->title = l10n_util::GetStringUTF8(
      IDS_CHAT_UI_PERMISSION_CHALLENGE_WEB_TOOL_HEADER);
  challenge->description = GetPermissionChallengeDescription(tool_use);
  // Every tool a page exposes has a standing permission in the website tools
  // dialog for the answer to be recorded as.
  challenge->supports_allow_session = true;
  return challenge;
}

void ContentTool::UserPermissionGranted(
    const std::string& tool_use_id,
    const mojom::PermissionChallenge& challenge) {
  granted_tool_use_id_ = tool_use_id;
}

void ContentTool::SetUserPermissionStrategy(mojom::ToolPermission permission) {
  user_permission_strategy_ = permission;
}

std::optional<std::string> ContentTool::GetPermissionChallengeDescription(
    const mojom::ToolUseEvent& tool_use) const {
  // Provide a human-readable, markdown-formatted description naming the
  // site-registered tool and the site's origin, instead of the mangled
  // model-facing tool name. Both the tool name and the site are
  // site-controlled, so each goes through EscapeMarkdown() to stop the site
  // injecting markdown into the prompt.
  content::RenderFrameHost* rfh = rfh_.AsRenderFrameHostIfValid();
  if (!rfh) {
    return std::nullopt;
  }
  const url::Origin& origin = rfh->GetLastCommittedOrigin();
  // Tools are only attached to http(s) documents, so an opaque origin here is
  // a document sandboxed via CSP: the origin has no serialization, but the
  // committed URL still carries the real host, which is what the user needs to
  // see. Both are escaped like the tool name, so no path can skip escaping.
  const std::string site_display = EscapeMarkdown(
      origin.opaque() ? rfh->GetLastCommittedURL().host() : origin.Serialize());
  // Schemes with no host (data:, about:, blob:) should never reach here. If one
  // does, omit the description rather than prompt the user to authorise a tool
  // on an empty site - the caller still raises the challenge, just unnamed.
  if (site_display.empty()) {
    return std::nullopt;
  }
  return l10n_util::GetStringFUTF8(
      IDS_CHAT_UI_PERMISSION_CHALLENGE_WEB_TOOL_SUMMARY,
      base::UTF8ToUTF16(EscapeMarkdown(internal_tool_name_)),
      base::UTF8ToUTF16(site_display));
}

void ContentTool::UseTool(const std::string& input_json,
                          UseToolCallback callback) {
  content::RenderFrameHost* rfh = rfh_.AsRenderFrameHostIfValid();
  if (!rfh) {
    std::move(callback).Run({}, {});
    return;
  }
  mojo::Remote<mojom::PageContentExtractor> extractor;
  rfh->GetRemoteInterfaces()->GetInterface(
      extractor.BindNewPipeAndPassReceiver());
  auto* extractor_ptr = extractor.get();
  // Models may emit an empty string for a tool that takes no parameters. The
  // renderer parses this as JSON and fails ("Failed to parse input arguments"),
  // so normalize it to an empty object.
  const std::string& tool_input = input_json.empty() ? "{}" : input_json;
  extractor_ptr->ExecuteContentTool(
      internal_tool_name_, tool_input,
      base::BindOnce(
          [](UseToolCallback cb, mojo::Remote<mojom::PageContentExtractor>,
             const std::optional<std::string>& result) {
            std::move(cb).Run(CreateContentBlocksForText(result.value_or("")),
                              {});
          },
          std::move(callback), std::move(extractor)));
}

}  // namespace ai_chat
