// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ai_chat/core/browser/test/mock_associated_content.h"

#include "brave/components/ai_chat/core/browser/associated_content_delegate.h"

namespace ai_chat {

MockAssociatedContent::MockAssociatedContent() {
  // Match the default behavior of AssociatedContentDelegate::GetContentTools:
  // run the callback immediately with no tools, so AssociatedContentManager's
  // BarrierClosure can complete in tests that do not opt in to tools.
  ON_CALL(*this, GetContentTools).WillByDefault([](GetContentToolsCallback cb) {
    std::move(cb).Run({});
  });
}
MockAssociatedContent::~MockAssociatedContent() = default;

void MockAssociatedContent::SetTitle(std::u16string title) {
  AssociatedContentDelegate::SetTitle(std::move(title));
}

void MockAssociatedContent::OnNewPage(int64_t navigation_id) {
  AssociatedContentDelegate::OnNewPage(navigation_id);
}

url::Origin MockAssociatedContent::GetOrigin() const {
  return origin_ ? *origin_ : AssociatedContentDelegate::GetOrigin();
}

bool MockAssociatedContent::IsAttachableToTurn() const {
  return is_attachable_to_turn_;
}

void MockAssociatedContent::GetContent(GetPageContentCallback callback) {
  set_cached_page_content(PageContent(
      text_content_,
      content_type_.value_or(is_video_ ? mojom::ContentType::VideoTranscript
                                       : mojom::ContentType::PageContent)));
  std::move(callback).Run(cached_page_content_);
}

}  // namespace ai_chat
