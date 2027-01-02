/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_shields/content_hash_checker_impl.h"

#include <optional>
#include <utility>

#include "base/containers/span.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/brave_shields/brave_shields_web_contents_observer.h"
#include "brave/components/brave_shields/core/browser/content_hash_list.h"
#include "brave/components/brave_shields/core/common/brave_shield_constants.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/content/public/browser/devtools/adblock_devtools_instumentation.h"
#include "chrome/browser/content_settings/cookie_settings_factory.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/render_frame_host.h"
#include "crypto/hash.h"
#include "mojo/public/cpp/bindings/self_owned_receiver.h"
#include "third_party/blink/public/mojom/devtools/console_message.mojom.h"
#include "url/gurl.h"

namespace brave_shields {

namespace {

// Blink's ids are short ("<pid>.<n>" or a token); anything else is bogus.
constexpr size_t kMaxDevToolsRequestIdLength = 64;

}  // namespace

// static
void ContentHashCheckerImpl::Create(
    content::RenderFrameHost* render_frame_host,
    mojo::PendingReceiver<mojom::ContentHashChecker> receiver) {
  if (!base::FeatureList::IsEnabled(
          features::kBraveAdblockContentHashBlocking)) {
    return;
  }
  mojo::MakeSelfOwnedReceiver(
      std::make_unique<ContentHashCheckerImpl>(render_frame_host),
      std::move(receiver));
}

ContentHashCheckerImpl::ContentHashCheckerImpl(
    content::RenderFrameHost* render_frame_host)
    : frame_id_(render_frame_host->GetGlobalId()),
      checker_(g_brave_browser_process->ad_block_service(),
               ContentHashList::GetInstance(),
               HostContentSettingsMapFactory::GetForProfile(
                   render_frame_host->GetBrowserContext()),
               CookieSettingsFactory::GetForProfile(Profile::FromBrowserContext(
                   render_frame_host->GetBrowserContext()))) {}

ContentHashCheckerImpl::~ContentHashCheckerImpl() = default;

void ContentHashCheckerImpl::CheckScript(
    const GURL& url,
    const std::vector<uint8_t>& sha256,
    uint64_t size,
    const std::optional<std::string>& devtools_request_id,
    CheckScriptCallback callback) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  // The renderer is untrusted: re-validate everything it sent. The core
  // re-checks the hash, size and scheme.
  content::RenderFrameHost* rfh = content::RenderFrameHost::FromID(frame_id_);
  if (!rfh || sha256.size() != crypto::hash::kSha256Size) {
    std::move(callback).Run(mojom::ContentHashAction::kAllow, std::nullopt);
    return;
  }

  brave_shields::ContentHashChecker::Request request;
  request.url = url;
  base::span(request.sha256).copy_from(sha256);
  request.size = size;
  request.top_frame_url = rfh->GetOutermostMainFrame()->GetLastCommittedURL();
  request.initiator = rfh->GetLastCommittedOrigin();
  request.kind = ContentHashResourceKind::kScript;

  // Renderer-supplied; at worst it mislabels a request in this frame's own
  // DevTools.
  std::optional<std::string> request_id;
  if (devtools_request_id && !devtools_request_id->empty() &&
      devtools_request_id->size() <= kMaxDevToolsRequestIdLength &&
      base::IsStringASCII(*devtools_request_id)) {
    request_id = devtools_request_id;
    request.want_devtools_info = true;
  }

  checker_.Check(
      request, base::BindOnce(&ContentHashCheckerImpl::OnChecked,
                              weak_factory_.GetWeakPtr(), std::move(request_id),
                              url, std::move(callback)));
}

void ContentHashCheckerImpl::OnChecked(
    const std::optional<std::string>& devtools_request_id,
    const GURL& url,
    CheckScriptCallback callback,
    brave_shields::ContentHashChecker::Result result) {
  content::RenderFrameHost* rfh = content::RenderFrameHost::FromID(frame_id_);
  if (rfh && devtools_request_id && result.devtools_info) {
    content::devtools_instrumentation::SendAdblockInfo(
        rfh->GetGlobalFrameToken(), *devtools_request_id,
        *result.devtools_info);
  }

  if (result.action == mojom::ContentHashAction::kAllow) {
    std::move(callback).Run(mojom::ContentHashAction::kAllow, std::nullopt);
    return;
  }

  const bool replace = result.action == mojom::ContentHashAction::kReplace;
  if (rfh) {
    BraveShieldsWebContentsObserver::DispatchBlockedEvent(
        url, rfh->GetGlobalFrameToken(), kAds);
    // Explains the otherwise silent replacement or bare ERR_BLOCKED_BY_CLIENT.
    rfh->AddMessageToConsole(
        blink::mojom::ConsoleMessageLevel::kInfo,
        base::StrCat({"Brave Shields ", replace ? "replaced " : "blocked ",
                      url.spec(), replace ? " with a stub" : "",
                      ": its content matches a known tracker script (checked "
                      "as ",
                      result.canonical_url.spec(), ")."}));
  }

  if (replace) {
    std::move(callback).Run(mojom::ContentHashAction::kReplace,
                            std::move(result.replacement));
    return;
  }
  std::move(callback).Run(mojom::ContentHashAction::kBlock, std::nullopt);
}

}  // namespace brave_shields
