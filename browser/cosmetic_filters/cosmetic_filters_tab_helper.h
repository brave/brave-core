// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_COSMETIC_FILTERS_COSMETIC_FILTERS_TAB_HELPER_H_
#define BRAVE_BROWSER_COSMETIC_FILTERS_COSMETIC_FILTERS_TAB_HELPER_H_

#include <string>

#include "brave/components/cosmetic_filters/common/cosmetic_filters.mojom.h"
#include "brave/components/cosmetic_filters/common/element_picker_card.mojom.h"
#include "content/public/browser/frame_tree_node_id.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/render_frame_host_receiver_set.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "third_party/blink/public/common/tokens/tokens.h"

namespace cosmetic_filters {
// A tab helper to communicate with instances of CosmeticFiltersJSHandler.
// Currently it's created on demand and used for Content Picker feature.
//
// It also relays between the two halves of the element picker: the page agent,
// which runs in the page's isolated world, and the picker card, which runs in
// a `chrome-untrusted://element-picker` subframe of the same page. The two
// never talk directly, so the page cannot reach into the card.
class CosmeticFiltersTabHelper
    : public content::WebContentsUserData<CosmeticFiltersTabHelper>,
      public content::WebContentsObserver,
      public mojom::CosmeticFiltersHandler,
      public mojom::ElementPickerCardHandler {
 public:
  CosmeticFiltersTabHelper(const CosmeticFiltersTabHelper&) = delete;
  CosmeticFiltersTabHelper& operator=(const CosmeticFiltersTabHelper&) = delete;
  ~CosmeticFiltersTabHelper() override;

  static void LaunchContentPicker(content::WebContents* web_contents);

  static void BindCosmeticFiltersHandler(
      content::RenderFrameHost* rfh,
      mojo::PendingAssociatedReceiver<mojom::CosmeticFiltersHandler> receiver);

  // Binds the picker card. Rejected unless `rfh` is the frame this tab helper
  // itself navigated to the card.
  static void BindElementPickerCardHandler(
      content::RenderFrameHost* rfh,
      mojo::PendingReceiver<mojom::ElementPickerCardHandler> receiver);

 private:
  // mojom::CosmeticFiltersHandler:
  void AttachElementPickerCard(
      const blink::LocalFrameToken& frame_token) override;
  void OnTargetSelected(bool is_valid, const std::string& selector) override;
  void SetCardMinimized(bool minimized) override;
  void SetCardPortraitOrientation(bool portrait) override;
  void CloseElementPicker() override;

  // mojom::ElementPickerCardHandler:
  void Init(mojo::PendingRemote<mojom::ElementPickerCard> card,
            InitCallback callback) override;
  void GetThemeInfo(GetThemeInfoCallback callback) override;
  void SetSelectorSpecificity(uint32_t specificity) override;
  void PreviewSelector(const std::string& selector) override;
  void CreateFilter(const std::string& selector) override;
  void ManageCustomFilters() override;
  void Quit() override;
  void SetCardSize(bool minimized, uint32_t width, uint32_t height) override;

  // content::WebContentsObserver:
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;
  void PrimaryPageChanged(content::Page& page) override;

  friend class content::WebContentsUserData<CosmeticFiltersTabHelper>;

  explicit CosmeticFiltersTabHelper(content::WebContents* web_contents);

  // Whether the message being dispatched came from the running picker's page
  // agent.
  bool IsFromPickerPageAgent();

  // Returns the page agent of the frame the picker was launched in, or an
  // unbound remote if the picker is not running.
  mojo::AssociatedRemote<mojom::CosmeticFiltersAgent> GetPageAgent();

  void ClosePicker();

  content::RenderFrameHostReceiverSet<mojom::CosmeticFiltersHandler> receivers_;

  // Valid while the picker is running. The card is identified by frame tree
  // node rather than by `RenderFrameHost`, because the card's frame is
  // replaced on navigation.
  content::FrameTreeNodeId card_frame_tree_node_id_;
  content::GlobalRenderFrameHostId picker_page_agent_id_;
  bool card_portrait_ = false;

  mojo::Receiver<mojom::ElementPickerCardHandler> card_receiver_{this};
  mojo::Remote<mojom::ElementPickerCard> card_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};
}  // namespace cosmetic_filters
#endif  // BRAVE_BROWSER_COSMETIC_FILTERS_COSMETIC_FILTERS_TAB_HELPER_H_
