/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_CONTENT_PUBLIC_BROWSER_DEVTOOLS_ADBLOCK_DEVTOOLS_INSTUMENTATION_H_
#define BRAVE_CONTENT_PUBLIC_BROWSER_DEVTOOLS_ADBLOCK_DEVTOOLS_INSTUMENTATION_H_

#include <cstdint>
#include <optional>
#include <string>

#include "content/common/content_export.h"
#include "content/public/browser/global_routing_id.h"
#include "third_party/blink/public/mojom/loader/resource_load_info.mojom.h"
#include "url/gurl.h"

namespace content {
class NavigationHandle;
}

namespace content::devtools_instrumentation {

// Matches to adblock FilterRuleInfo.
struct CONTENT_EXPORT AdblockFilterRuleInfo {
  std::string raw_line;
  uint32_t source_index = 0;
  uint32_t line_number = 0;
  std::string source_title;
};

struct CONTENT_EXPORT AdblockInfo {
  AdblockInfo();
  ~AdblockInfo();
  AdblockInfo(const AdblockInfo&);
  AdblockInfo(AdblockInfo&&);
  AdblockInfo& operator=(const AdblockInfo&);
  AdblockInfo& operator=(AdblockInfo&&);

  // Check context
  GURL request_url;
  GURL checked_url;
  std::string source_host;
  std::optional<blink::mojom::ResourceType> resource_type;
  bool aggressive = false;

  // Result
  bool blocked = false;
  bool did_match_important_rule = false;
  bool did_match_rule = false;
  bool did_match_exception = false;
  bool has_mock_data = false;
  std::optional<std::string> rewritten_url;
  std::optional<AdblockFilterRuleInfo> filter;
  std::optional<AdblockFilterRuleInfo> exception;
  // Set when matched by content hash (CARB); `checked_url` is then the
  // canonical URL for that content.
  std::optional<std::string> content_hash;
};

CONTENT_EXPORT void SendAdblockInfo(
    content::GlobalRenderFrameHostToken render_frame_token,
    const std::string& request_id,
    const AdblockInfo& info);

CONTENT_EXPORT void SendAdblockInfo(content::NavigationHandle* handle,
                                    const AdblockInfo& info);

}  // namespace content::devtools_instrumentation

#endif  // BRAVE_CONTENT_PUBLIC_BROWSER_DEVTOOLS_ADBLOCK_DEVTOOLS_INSTUMENTATION_H_
