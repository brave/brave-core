/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/peek/peek_contents.h"

#include <optional>
#include <utility>

#include "base/check.h"
#include "base/feature_list.h"
#include "base/memory/weak_ptr.h"
#include "brave/browser/ui/peek/peek_contents_features.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/tab_contents/tab_util.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/input/native_web_keyboard_event.h"
#include "content/public/browser/keyboard_event_processing_result.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/mojom/window_open_disposition.mojom-shared.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/common/features.h"
#endif

namespace {

const content::StoragePartitionConfig& GetStoragePartitionConfig(
    content::WebContents& web_contents) {
  return web_contents.GetSiteInstance()
      ->GetSecurityPrincipal()
      .GetStoragePartitionConfig();
}

#if BUILDFLAG(ENABLE_CONTAINERS)
// Peek must load in the source tab's container, like a link opened in a new
// tab would.
std::optional<content::StoragePartitionConfig> GetStoragePartitionToInherit(
    content::WebContents& source) {
  if (!base::FeatureList::IsEnabled(containers::features::kContainers)) {
    return std::nullopt;
  }
  return containers::MaybeInheritStoragePartition(
      GetStoragePartitionConfig(source));
}
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

}  // namespace

// static
std::unique_ptr<content::WebContents> PeekContents::CreateWebContents(
    Profile* profile,
    const GURL& url,
    content::WebContents& source) {
  content::WebContents::CreateParams params(
      profile,
      tab_util::GetSiteInstanceForNewTab(profile, url
#if BUILDFLAG(ENABLE_CONTAINERS)
                                         ,
                                         GetStoragePartitionToInherit(source)
#endif
                                             ));
  std::unique_ptr<content::WebContents> contents =
      content::WebContents::Create(params);
  // Fail closed rather than load the page with another partition's cookies
  // and storage, e.g. a container tab's link in the default partition.
  if (GetStoragePartitionConfig(*contents) !=
      GetStoragePartitionConfig(source)) {
    return nullptr;
  }
  return contents;
}

PeekContents::PeekContents(BrowserWindowInterface& browser,
                           Delegate& delegate,
                           std::unique_ptr<content::WebContents> contents)
    : web_contents_(std::move(contents)),
      browser_(browser),
      delegate_(delegate) {
  CHECK(web_contents_);
  features_ = std::make_unique<PeekContentsFeatures>(*web_contents_);
  web_contents_->SetDelegate(this);
}

PeekContents::~PeekContents() {
  if (web_contents_) {
    web_contents_->SetDelegate(nullptr);
  }
}

std::unique_ptr<content::WebContents> PeekContents::ReleaseWebContents() {
  if (web_contents_) {
    web_contents_->SetDelegate(nullptr);
  }
  return std::move(web_contents_);
}

content::WebContents* PeekContents::OpenURLFromTab(
    content::WebContents* source,
    const content::OpenURLParams& params,
    base::OnceCallback<void(content::NavigationHandle&)>
        navigation_handle_callback) {
  if (params.disposition != ui::mojom::WindowOpenDisposition::kCurrentTab) {
    // A new URL should be opened in the browser rather than in Peek.
    return browser_->OpenURL(params, std::move(navigation_handle_callback));
  }

  base::WeakPtr<content::NavigationHandle> handle =
      source->GetController().LoadURLWithParams(
          content::NavigationController::LoadURLParams(params));
  if (handle && navigation_handle_callback) {
    std::move(navigation_handle_callback).Run(*handle);
  }
  return source;
}

void PeekContents::CloseContents(content::WebContents* source) {
  delegate_->OnPeekContentsCloseRequested();
}

void PeekContents::NavigationStateChanged(
    content::WebContents* source,
    content::InvalidateTypes changed_flags) {
  delegate_->OnPeekContentsNavigationStateChanged();
}

void PeekContents::VisibleSecurityStateChanged(content::WebContents* source) {
  delegate_->OnPeekContentsNavigationStateChanged();
}

content::KeyboardEventProcessingResult PeekContents::PreHandleKeyboardEvent(
    content::WebContents* source,
    const input::NativeWebKeyboardEvent& event) {
  return delegate_->OnPeekContentsPreHandleKeyboardEvent(event);
}
