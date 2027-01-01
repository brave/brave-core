/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_SIDE_PANEL_WALLET_WALLET_SIDE_PANEL_WEB_VIEW_H_
#define BRAVE_BROWSER_UI_VIEWS_SIDE_PANEL_WALLET_WALLET_SIDE_PANEL_WEB_VIEW_H_

#include <memory>

#include "chrome/browser/ui/views/side_panel/side_panel_web_ui_view.h"

class Profile;
class SidePanelEntryScope;
class WalletSidePanelContentsWrapper;

namespace brave_wallet {
class WalletPanelOcclusionDetector;
}  // namespace brave_wallet

// Hosts WalletPanelUI in the side panel with auto-resize disabled so content
// fills the panel. Ownership of the contents wrapper lives on this view.
class WalletSidePanelWebView : public SidePanelWebUIView {
  METADATA_HEADER(WalletSidePanelWebView, SidePanelWebUIView)

 public:
  static std::unique_ptr<views::View> CreateView(Profile* profile,
                                                 SidePanelEntryScope& scope);

  WalletSidePanelWebView(
      SidePanelEntryScope& scope,
      std::unique_ptr<WalletSidePanelContentsWrapper> contents_wrapper);
  WalletSidePanelWebView(const WalletSidePanelWebView&) = delete;
  WalletSidePanelWebView& operator=(const WalletSidePanelWebView&) = delete;
  ~WalletSidePanelWebView() override;

  // views::View:
  void AddedToWidget() override;
  void RemovedFromWidget() override;

 private:
  // Tells the panel whether another window covers it, so that it can ask the
  // user to continue before showing anything they may not have been able to
  // see.
  void ReportOcclusion(bool occluded);

  std::unique_ptr<WalletSidePanelContentsWrapper> contents_wrapper_;
  // Only exists while the view is in a widget.
  std::unique_ptr<brave_wallet::WalletPanelOcclusionDetector>
      occlusion_detector_;
};

#endif  // BRAVE_BROWSER_UI_VIEWS_SIDE_PANEL_WALLET_WALLET_SIDE_PANEL_WEB_VIEW_H_
