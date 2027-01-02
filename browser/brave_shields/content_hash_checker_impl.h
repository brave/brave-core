/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_BRAVE_SHIELDS_CONTENT_HASH_CHECKER_IMPL_H_
#define BRAVE_BROWSER_BRAVE_SHIELDS_CONTENT_HASH_CHECKER_IMPL_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "brave/components/brave_shields/content/browser/content_hash_checker.h"
#include "brave/components/brave_shields/core/common/content_hash_checker.mojom.h"
#include "content/public/browser/global_routing_id.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"

class GURL;

namespace content {
class RenderFrameHost;
}  // namespace content

namespace brave_shields {

// Per-frame mojo adapter for ContentHashChecker: validates what the renderer
// sent, fills in the frame's context, and reports the result to the frame's
// Shields counter, console and DevTools.
class ContentHashCheckerImpl : public mojom::ContentHashChecker {
 public:
  static void Create(content::RenderFrameHost* render_frame_host,
                     mojo::PendingReceiver<mojom::ContentHashChecker> receiver);

  explicit ContentHashCheckerImpl(content::RenderFrameHost* render_frame_host);
  ContentHashCheckerImpl(const ContentHashCheckerImpl&) = delete;
  ContentHashCheckerImpl& operator=(const ContentHashCheckerImpl&) = delete;
  ~ContentHashCheckerImpl() override;

  // mojom::ContentHashChecker:
  void CheckScript(const GURL& url,
                   const std::vector<uint8_t>& sha256,
                   uint64_t size,
                   const std::optional<std::string>& devtools_request_id,
                   CheckScriptCallback callback) override;

 private:
  void OnChecked(const std::optional<std::string>& devtools_request_id,
                 const GURL& url,
                 CheckScriptCallback callback,
                 brave_shields::ContentHashChecker::Result result);

  const content::GlobalRenderFrameHostId frame_id_;
  brave_shields::ContentHashChecker checker_;
  base::WeakPtrFactory<ContentHashCheckerImpl> weak_factory_{this};
};

}  // namespace brave_shields

#endif  // BRAVE_BROWSER_BRAVE_SHIELDS_CONTENT_HASH_CHECKER_IMPL_H_
