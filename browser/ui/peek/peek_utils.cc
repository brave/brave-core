/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/peek/peek_utils.h"

#include <utility>

#include "base/memory/scoped_refptr.h"
#include "brave/browser/ui/peek/public/peek_controller.h"
#include "content/public/browser/initiator_navigation_state.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace peek {

bool IsPeekableURL(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS();
}

bool IsPeekableInitiator(const url::Origin& origin) {
  return !origin.opaque() && (origin.scheme() == url::kHttpScheme ||
                              origin.scheme() == url::kHttpsScheme);
}

bool IsShiftClickOpen(const content::OpenURLParams& params) {
  return params.disposition == WindowOpenDisposition::kNewWindow &&
         params.is_renderer_initiated && params.user_gesture &&
         IsPeekableURL(params.url);
}

bool CanOpenInPeek(const content::OpenURLParams& params) {
  return IsPeekableURL(params.url) && params.initiator_origin.has_value() &&
         IsPeekableInitiator(*params.initiator_origin) &&
         params.initiator_navigation_state;
}

bool CanOpenLinkInPeek(BrowserWindowInterface* browser,
                       content::WebContents* source,
                       const GURL& url,
                       const url::Origin& frame_origin) {
  if (!IsPeekableURL(url) || !IsPeekableInitiator(frame_origin)) {
    return false;
  }
  auto* controller = PeekController::From(browser);
  return controller && controller->CanOpenFrom(source);
}

void OpenLinkInPeek(BrowserWindowInterface* browser,
                    content::WebContents* source,
                    content::RenderFrameHost* initiator_frame,
                    const url::Origin& frame_origin,
                    content::OpenURLParams params) {
  auto* controller = PeekController::From(browser);
  if (!controller || !source) {
    return;
  }

  // The menu can outlive the document it was opened on.
  if (!initiator_frame || !initiator_frame->IsActive() ||
      initiator_frame->GetLastCommittedOrigin() != frame_origin) {
    return;
  }
  scoped_refptr<content::InitiatorNavigationState> initiator_state =
      initiator_frame->GetCurrentInitiatorNavigationState();
  // Fail closed: don't fall back to a load with only the initiator's origin.
  if (!initiator_state) {
    return;
  }

  // Load the link as if it was clicked in `initiator_frame`, with the frame's
  // policies and not only its origin, like Chromium's own link handlers do.
  // The state comes from the browser, never from the renderer.
  params.is_renderer_initiated = true;
  params.user_gesture = true;
  params.initiator_navigation_state = std::move(initiator_state);
  params.initiator_origin = initiator_frame->GetLastCommittedOrigin();
  params.initiator_frame_token = initiator_frame->GetFrameToken();
  params.initiator_process_id =
      initiator_frame->GetProcess()->GetID().GetUnsafeValue();
  params.source_site_instance = initiator_frame->GetSiteInstance();
  controller->Open(*source, params);
}

}  // namespace peek
