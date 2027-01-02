// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/views/side_panel/ai_chat/ai_chat_movable_side_panel_web_view.h"

#include <memory>
#include <utility>

#include "base/check.h"
#include "base/functional/callback.h"
#include "brave/browser/ui/views/side_panel/ai_chat/ai_chat_side_panel_tab_transfer_bridge.h"
#include "brave/browser/ui/views/side_panel/side_panel_link_opener.h"
#include "brave/components/ai_chat/core/common/ai_chat_urls.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/constants/webui_url_constants.h"
#include "chrome/browser/file_select_helper.h"
#include "chrome/browser/media/webrtc/media_capture_devices_dispatcher.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_scope.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/browser/ui/views/side_panel/side_panel_web_ui_view.h"
#include "chrome/browser/ui/views/status_bubble_views.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "components/web_modal/web_contents_modal_dialog_manager.h"
#include "content/public/browser/file_select_listener.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/common/referrer.h"
#include "extensions/buildflags/buildflags.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/compositor/layer.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
#include "extensions/browser/view_type_utils.h"
#include "extensions/common/mojom/view_type.mojom.h"
#endif

namespace {

// Creates a fresh AI Chat `WebContents` for the side panel, wiring up the WebUI
// embedding context from `scope` (mirrors `SidePanelWebUIView`) so links, modal
// dialogs and the hosting browser resolve correctly.
std::unique_ptr<content::WebContents> CreateFreshAIChatContents(
    Profile* profile,
    bool is_tab_associated,
    SidePanelEntryScope& scope) {
  auto web_contents =
      content::WebContents::Create(content::WebContents::CreateParams(profile));

  if (scope.get_scope_type() == SidePanelEntryScope::ScopeType::kBrowser) {
    webui::SetBrowserWindowInterface(web_contents.get(),
                                     &scope.GetBrowserWindowInterface());
  } else {
    webui::SetTabInterface(web_contents.get(), &scope.GetTabInterface());
  }

  web_contents->GetController().LoadURLWithParams(
      content::NavigationController::LoadURLParams(
          is_tab_associated ? ai_chat::TabAssociatedConversationUrl()
                            : GURL(kAIChatUIURL)));
  return web_contents;
}

}  // namespace

// static
std::unique_ptr<views::View> AIChatMovableSidePanelWebView::CreateView(
    Profile* profile,
    bool is_tab_associated,
    SidePanelEntryScope& scope) {
  CHECK(profile);

  auto web_view = std::make_unique<AIChatMovableSidePanelWebView>(profile);

  AIChatSidePanelTabTransferBridge* transfer_bridge =
      AIChatSidePanelTabTransferBridge::From(
          &scope.GetBrowserWindowInterface());

  if (transfer_bridge && transfer_bridge->HasPendingTransfer()) {
    // A full-page AI Chat is being moved into the side panel: adopt that live
    // `WebContents` instead of creating a fresh one, so the conversation's
    // renderer/scroll/Mojo state is preserved.
    std::unique_ptr<content::WebContents> moved_in =
        transfer_bridge->TakePendingContents();
    // The contents' tab associations were torn down when it was detached from
    // the tab strip, which leaves a stale tab tracker in the webui embedding
    // context. Re-establish the browser-window association (mirroring
    // `ContextualTasksSidePanelCoordinator::SetBrowserWindowInterface`) so
    // links and modal dialogs still resolve the hosting window while it is
    // panel-hosted, and so the reverse move can later hand it back to a tab.
    webui::SetTabInterface(moved_in.get(), nullptr);
    webui::SetBrowserWindowInterface(moved_in.get(),
                                     &scope.GetBrowserWindowInterface());
    web_view->AdoptWebContents(std::move(moved_in));
  } else {
    web_view->AdoptWebContents(
        CreateFreshAIChatContents(profile, is_tab_associated, scope));
  }

  return web_view;
}

AIChatMovableSidePanelWebView::AIChatMovableSidePanelWebView(Profile* profile)
    : views::WebView(profile),
      status_bubble_(std::make_unique<StatusBubbleViews>(this)) {
  // Use the shared side panel web view id so the hosted contents is
  // discoverable by the same lookups the wrapper-based view supports (e.g.
  // `SidePanelCoordinator::GetWebContentsForTest` and the webui_browser side
  // panel), keeping parity with the flag-off `SidePanelWebUIView`.
  SetID(SidePanelWebUIView::kSidePanelWebViewId);
  // Paint to a non-opaque layer so the side panel's open/close content
  // transition can composite this view smoothly.
  SetPaintToLayer();
  layer()->SetFillsBoundsOpaquely(false);
}

AIChatMovableSidePanelWebView::~AIChatMovableSidePanelWebView() {
  SetWebContents(nullptr);
}

bool AIChatMovableSidePanelWebView::
    GetNeedsNotificationWhenVisibleBoundsChange() const {
  return true;
}

void AIChatMovableSidePanelWebView::OnVisibleBoundsChanged() {
  if (status_bubble_) {
    status_bubble_->Reposition();
  }
}

void AIChatMovableSidePanelWebView::UpdateTargetURL(
    content::WebContents* source,
    const GURL& url) {
  status_bubble_url_for_testing_ = url;
  if (status_bubble_) {
    status_bubble_->SetURL(url);
  }
}

void AIChatMovableSidePanelWebView::AdoptWebContents(
    std::unique_ptr<content::WebContents> web_contents) {
  owned_web_contents_ = std::move(web_contents);
  SetWebContents(owned_web_contents_.get());
}

std::unique_ptr<content::WebContents>
AIChatMovableSidePanelWebView::ReleaseWebContents() {
  // Detach the contents from the view (hides it and drops the modal-dialog
  // manager) without destroying it, then relinquish ownership.
  SetWebContents(nullptr);
  return std::move(owned_web_contents_);
}

void AIChatMovableSidePanelWebView::SetWebContents(
    content::WebContents* web_contents) {
  if (this->web_contents() == web_contents) {
    return;
  }

  if (this->web_contents() && !this->web_contents()->IsBeingDestroyed()) {
    this->web_contents()->WasHidden();
  }
  DetachWebContentsModalDialogManager(this->web_contents());

  AttachWebContentsModalDialogManager(web_contents);
  views::WebView::SetWebContents(web_contents);

  if (web_contents) {
    web_contents->WasShown();
    // Set `this` as the delegate to handle new tabs, links, file chooser and
    // media access requests.
    web_contents->SetDelegate(this);
#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
    // Mark as a component view. This keeps the side-panel contents out of the
    // extensions tab surface (e.g. chrome.tabs), and lets
    // `ChromeSpeechRecognitionManagerDelegate::CheckRenderFrameType()` permit
    // the Web Speech API that AI Chat uses for voice input.
    extensions::SetViewType(web_contents,
                            extensions::mojom::ViewType::kComponent);
#endif
  }
}

content::WebContents* AIChatMovableSidePanelWebView::AddNewContents(
    content::WebContents* source,
    std::unique_ptr<content::WebContents> new_contents,
    const GURL& target_url,
    ui::mojom::WindowOpenDisposition disposition,
    const blink::mojom::WindowFeatures& window_features,
    bool user_gesture,
    bool* was_blocked) {
  BrowserWindowInterface* browser = webui::GetBrowserWindowInterface(source);
  if (!browser) {
    return nullptr;
  }

  // If AI Chat is not open in the side panel, don't open the tab.
  if (SidePanelUI::From(browser)->GetCurrentEntryId() !=
      SidePanelEntryId::kChatUI) {
    return nullptr;
  }

  return brave::OpenSidePanelLinkContents(
      browser, std::move(new_contents), target_url, window_features,
      user_gesture,
      ai_chat::features::IsAIChatGlobalSidePanelEverywhereEnabled()
          ? brave::SidePanelLinkTarget::kActiveTab
          : brave::SidePanelLinkTarget::kNewForegroundTab);
}

void AIChatMovableSidePanelWebView::DidOpenRequestedURL(
    content::WebContents* new_contents,
    content::RenderFrameHost* source_render_frame_host,
    const GURL& url,
    const content::Referrer& referrer,
    ui::mojom::WindowOpenDisposition disposition,
    ui::PageTransition transition,
    bool started_from_context_menu,
    bool renderer_initiated) {
  brave::RecordSidePanelLinkOpener(new_contents, source_render_frame_host,
                                   referrer);
}

content::WebContents* AIChatMovableSidePanelWebView::OpenURLFromTab(
    content::WebContents* source,
    const content::OpenURLParams& params,
    base::OnceCallback<void(content::NavigationHandle&)>
        navigation_handle_callback) {
  BrowserWindowInterface* browser = webui::GetBrowserWindowInterface(source);
  if (browser &&
      (params.disposition ==
           ui::mojom::WindowOpenDisposition::kNewForegroundTab ||
       params.disposition ==
           ui::mojom::WindowOpenDisposition::kNewBackgroundTab ||
       params.disposition == ui::mojom::WindowOpenDisposition::kNewWindow ||
       params.disposition == ui::mojom::WindowOpenDisposition::kOffTheRecord)) {
    return browser->OpenURL(params, std::move(navigation_handle_callback));
  }
  return nullptr;
}

void AIChatMovableSidePanelWebView::RunFileChooser(
    content::RenderFrameHost* render_frame_host,
    scoped_refptr<content::FileSelectListener> listener,
    const blink::mojom::FileChooserParams& params) {
  FileSelectHelper::RunFileChooser(render_frame_host, std::move(listener),
                                   params);
}

void AIChatMovableSidePanelWebView::RequestMediaAccessPermission(
    content::WebContents* web_contents,
    const content::MediaStreamRequest& request,
    content::MediaResponseCallback callback) {
  MediaCaptureDevicesDispatcher::GetInstance()->ProcessMediaAccessRequest(
      web_contents, request, std::move(callback), /*extension=*/nullptr);
}

bool AIChatMovableSidePanelWebView::HandleKeyboardEvent(
    content::WebContents* source,
    const input::NativeWebKeyboardEvent& event) {
  return unhandled_keyboard_event_handler_.HandleKeyboardEvent(
      event, GetFocusManager());
}

web_modal::WebContentsModalDialogHost*
AIChatMovableSidePanelWebView::GetWebContentsModalDialogHost(
    content::WebContents* web_contents) {
  BrowserWindowInterface* browser =
      webui::GetBrowserWindowInterface(web_contents);
  if (!browser) {
    return nullptr;
  }
  return browser->GetWebContentsModalDialogHostForWindow();
}

void AIChatMovableSidePanelWebView::AttachWebContentsModalDialogManager(
    content::WebContents* web_contents) {
  if (!web_contents) {
    return;
  }
  web_modal::WebContentsModalDialogManager::CreateForWebContents(web_contents);
  web_modal::WebContentsModalDialogManager::FromWebContents(web_contents)
      ->SetDelegate(this);
}

void AIChatMovableSidePanelWebView::DetachWebContentsModalDialogManager(
    content::WebContents* web_contents) {
  if (!web_contents) {
    return;
  }
  auto* dialog_manager =
      web_modal::WebContentsModalDialogManager::FromWebContents(web_contents);
  if (dialog_manager) {
    dialog_manager->SetDelegate(nullptr);
  }
}

BEGIN_METADATA(AIChatMovableSidePanelWebView)
END_METADATA
