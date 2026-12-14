/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/wallet_bubble_manager_delegate_impl.h"

#include <memory>
#include <optional>
#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "brave/browser/brave_wallet/brave_wallet_context_utils.h"
#include "brave/browser/ui/brave_wallet/wallet_panel_occlusion_detector.h"
#include "brave/browser/ui/views/toolbar/wallet_button.h"
#include "brave/browser/ui/webui/brave_wallet/wallet_panel/wallet_panel_ui.h"
#include "chrome/browser/file_select_helper.h"
#include "chrome/browser/picture_in_picture/picture_in_picture_occlusion_observer.h"
#include "chrome/browser/picture_in_picture/scoped_picture_in_picture_occlusion_observation.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/views/bubble/webui_bubble_manager.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "components/grit/brave_components_strings.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_controller.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace brave_wallet {

class WalletWebUIBubbleDialogView : public WebUIBubbleDialogView,
                                    public PictureInPictureOcclusionObserver {
  METADATA_HEADER(WalletWebUIBubbleDialogView, WebUIBubbleDialogView)
 public:
  WalletWebUIBubbleDialogView(
      views::View* anchor_view,
      WebUIContentsWrapper* contents_wrapper,
      const std::optional<gfx::Rect>& anchor_rect = std::nullopt,
      views::BubbleBorder::Arrow arrow = views::BubbleBorder::TOP_RIGHT)
      : WebUIBubbleDialogView(views::BubbleAnchor(anchor_view),
                              contents_wrapper->GetWeakPtr(),
                              anchor_rect,
                              arrow) {
    set_close_on_deactivate(false);

    CHECK(anchor_widget());
    anchor_widget_observation_.Observe(
        anchor_widget()->GetPrimaryWindowWidget());
  }

  WalletWebUIBubbleDialogView(const WalletWebUIBubbleDialogView&) = delete;
  WalletWebUIBubbleDialogView& operator=(const WalletWebUIBubbleDialogView&) =
      delete;
  ~WalletWebUIBubbleDialogView() override = default;

  void RunFileChooser(content::RenderFrameHost* render_frame_host,
                      scoped_refptr<content::FileSelectListener> listener,
                      const blink::mojom::FileChooserParams& params) override {
    FileSelectHelper::RunFileChooser(render_frame_host, std::move(listener),
                                     params);
  }

  // views::BubbleDialogDelegateView:
  void AddedToWidget() override {
    WebUIBubbleDialogView::AddedToWidget();
    occlusion_observation_.Observe(GetWidget());
    popup_occlusion_detector_ = std::make_unique<WalletPanelOcclusionDetector>(
        GetWidget(), base::BindRepeating(
                         &WalletWebUIBubbleDialogView::OnPopupOcclusionChanged,
                         base::Unretained(this)));
  }

  // WebUIContentsWrapper::Host:
  void ShowUI() override {
    WebUIBubbleDialogView::ShowUI();
    // The panel can only be covered once it is visible. The WebUI exists by
    // now, so it can be told about a window that is already over the panel.
    if (popup_occlusion_detector_) {
      popup_occlusion_detector_->Update();
    }
    ReportOcclusion();
  }

  // PictureInPictureOcclusionObserver:
  void OnOcclusionStateChanged(bool occluded) override {
    picture_in_picture_occluded_ = occluded;
    ReportOcclusion();

    auto* web_contents = web_view()->GetWebContents();
    if (!web_contents) {
      return;
    }
    if (occluded) {
      ignore_input_events_ = web_contents->IgnoreInputEvents(std::nullopt);
    } else {
      ignore_input_events_.reset();
    }
  }

 private:
  void OnPopupOcclusionChanged(bool occluded) { ReportOcclusion(); }

  // Lets the panel know whether it is covered, so it can ask the user to
  // confirm before showing a request they may not have been able to see.
  void ReportOcclusion() {
    auto* web_contents = web_view() ? web_view()->GetWebContents() : nullptr;
    auto* web_ui = web_contents ? web_contents->GetWebUI() : nullptr;
    auto* controller = web_ui ? web_ui->GetController() : nullptr;
    auto* panel = controller ? controller->GetAs<WalletPanelUI>() : nullptr;
    if (!panel) {
      return;
    }
    panel->SetOccluded(
        picture_in_picture_occluded_ ||
        (popup_occlusion_detector_ && popup_occlusion_detector_->occluded()));
  }

  // WidgetObserver:
  void OnWidgetTreeActivated(views::Widget* root_widget,
                             views::Widget* active_widget) override {
    // Similar to what `ExtensionPopup::OnWidgetTreeActivated` does.

    if (!GetWidget()->IsVisible()) {
      return;
    }

    if (active_widget != GetWidget()) {
      GetWidget()->CloseWithReason(views::Widget::ClosedReason::kLostFocus);
    }
  }

  std::optional<content::WebContents::ScopedIgnoreInputEvents>
      ignore_input_events_;

  bool picture_in_picture_occluded_ = false;
  // Covers popups, which `occlusion_observation_` does not know about.
  std::unique_ptr<WalletPanelOcclusionDetector> popup_occlusion_detector_;

  ScopedPictureInPictureOcclusionObservation occlusion_observation_{this};

  base::ScopedObservation<views::Widget, views::WidgetObserver>
      anchor_widget_observation_{this};
};

BEGIN_METADATA(WalletWebUIBubbleDialogView)
END_METADATA

class WalletWebUIBubbleManager : public WebUIBubbleManagerImpl<WalletPanelUI>,
                                 public views::ViewObserver {
 public:
  WalletWebUIBubbleManager(views::View* anchor_view,
                           BrowserWindowInterface* browser,
                           content::WebContents* web_contents,
                           const GURL& webui_url,
                           int task_manager_string_id,
                           bool force_load_on_create)
      : WebUIBubbleManagerImpl(browser,
                               webui_url,
                               task_manager_string_id,
                               force_load_on_create),
        browser_(browser),
        web_contents_(web_contents),
        anchor_view_(anchor_view) {}

  bool ShowBubble() {
    return WebUIBubbleManagerImpl::ShowBubble(anchor_view_.get());
  }

  base::WeakPtr<WebUIBubbleDialogView> CreateWebUIBubbleDialog(
      Anchor anchor,
      views::BubbleBorder::Arrow arrow) override {
    // This is prevent duplicate logic of cached_contents_wrapper creation
    // so we close WebUIBubbleDialogView and re-create bubble with
    // WalletWebUIBubbleDialogView.
    auto bubble_view_to_close =
        WebUIBubbleManagerImpl::CreateWebUIBubbleDialog(anchor, arrow);
    auto* widget_to_close = bubble_view_to_close->GetWidget();
    if (widget_to_close) {
      widget_to_close->CloseNow();
    }
    auto* contents_wrapper = cached_contents_wrapper();
    CHECK(contents_wrapper);
    std::optional<gfx::Rect> anchor_rect;
    if (std::holds_alternative<gfx::Rect>(anchor)) {
      anchor_rect = std::get<gfx::Rect>(anchor);
    }
    auto bubble_view = std::make_unique<WalletWebUIBubbleDialogView>(
        anchor_view_, contents_wrapper, anchor_rect, arrow);
    bubble_view_ = bubble_view->GetWeakPtr();
    auto* widget =
        views::BubbleDialogDelegateView::CreateBubble(std::move(bubble_view));
    CHECK(widget);

    // Checking if we create WalletPanelUI instance of WebUI and
    // extracting WebUIContentsWrapper class to pass real browser delegate
    // into it to redirect popups to be opened as separate windows.
    // Set a callback to be possible to activate/deactivate wallet panel from
    // typescript side
    if (!contents_wrapper->web_contents()) {
      return bubble_view_;
    }
    content::WebUI* const webui = contents_wrapper->web_contents()->GetWebUI();
    if (!webui || !webui->GetController()) {
      return bubble_view_;
    }
    WalletPanelUI* wallet_panel =
        webui->GetController()->template GetAs<WalletPanelUI>();
    if (!wallet_panel) {
      return bubble_view_;
    }
    wallet_panel->SetTabWebContents(web_contents_);
    if (!browser_) {
      return bubble_view_;
    }
    // Redirect popups opened from the panel to open as separate popup windows.
    contents_wrapper->SetWebContentsAddNewContentsBrowser(
        browser_->GetWeakPtr());

    return bubble_view_;
  }

  void OnWidgetDestroying(views::Widget* widget) override {
    if (auto* contents_wrapper = cached_contents_wrapper()) {
      contents_wrapper->CloseTrackedPopups();
    }

    WebUIBubbleManagerImpl::OnWidgetDestroying(widget);
  }

  content::WebContents* GetWebContentsForTesting() {
    if (!bubble_view_) {
      return nullptr;
    }
    return bubble_view_->web_view()->GetWebContents();
  }

  views::Widget* GetBubbleWidgetForTesting() { return GetBubbleWidget(); }

 private:
  const raw_ptr<BrowserWindowInterface> browser_;
  const raw_ptr<content::WebContents> web_contents_;
  const raw_ptr<views::View> anchor_view_;
  base::WeakPtr<WebUIBubbleDialogView> bubble_view_ = nullptr;
  base::WeakPtrFactory<WalletWebUIBubbleManager> weak_factory_{this};
};

// static
std::unique_ptr<WalletBubbleManagerDelegate>
WalletBubbleManagerDelegate::MaybeCreate(content::WebContents* web_contents,
                                         const GURL& webui_url) {
  if (!IsAllowedForContext(web_contents->GetBrowserContext())) {
    return nullptr;
  }

  return std::make_unique<WalletBubbleManagerDelegateImpl>(web_contents,
                                                           webui_url);
}

WalletBubbleManagerDelegateImpl::WalletBubbleManagerDelegateImpl(
    content::WebContents* web_contents,
    const GURL& webui_url)
    : web_contents_(web_contents) {
  BrowserWindowInterface* browser =
      GlobalBrowserCollection::GetInstance()->FindBrowserWithTab(web_contents_);
  DCHECK(browser);

  views::View* anchor_view;
  if (browser->GetType() == BrowserWindowInterface::Type::TYPE_NORMAL) {
    // Normal windows always have a wallet button in their toolbar, even when
    // it is hidden.
    anchor_view = CHECK_DEREF(WalletButton::From(browser)).GetAsAnchorView();
  } else {
    anchor_view =
        BrowserView::GetBrowserViewForBrowser(browser)->top_container();
  }

  DCHECK(anchor_view);
  webui_bubble_manager_ = std::make_unique<WalletWebUIBubbleManager>(
      anchor_view, browser, web_contents_, webui_url,
      IDS_ACCNAME_BRAVE_WALLET_BUTTON,
      /*force_load_on_create=*/false);
}

WalletBubbleManagerDelegateImpl::~WalletBubbleManagerDelegateImpl() {
  if (webui_bubble_manager_) {
    webui_bubble_manager_->CloseBubble();
  }
}

void WalletBubbleManagerDelegateImpl::ShowBubble() {
  webui_bubble_manager_->ShowBubble();
}

content::WebContents*
WalletBubbleManagerDelegateImpl::GetWebContentsForTesting() {
  return webui_bubble_manager_->GetWebContentsForTesting();
}

void WalletBubbleManagerDelegateImpl::CloseBubble() {
  webui_bubble_manager_->CloseBubble();
}

bool WalletBubbleManagerDelegateImpl::IsShowingBubble() {
  return webui_bubble_manager_ && webui_bubble_manager_->GetBubbleWidget();
}

bool WalletBubbleManagerDelegateImpl::IsBubbleClosedForTesting() {
  return !webui_bubble_manager_ || !webui_bubble_manager_->GetBubbleWidget() ||
         webui_bubble_manager_->GetBubbleWidget()->IsClosed();
}

views::Widget* WalletBubbleManagerDelegateImpl::GetBubbleWidgetForTesting() {
  if (!webui_bubble_manager_) {
    return nullptr;
  }
  return webui_bubble_manager_->GetBubbleWidgetForTesting();  // IN-TEST
}

}  // namespace brave_wallet
