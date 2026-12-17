// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_TEST_MOCK_ASSOCIATED_CONTENT_H_
#define BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_TEST_MOCK_ASSOCIATED_CONTENT_H_

#include <optional>
#include <string>

#include "base/memory/weak_ptr.h"
#include "brave/components/ai_chat/core/browser/associated_content_delegate.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ai_chat {

class MockAssociatedContent : public AssociatedContentDelegate {
 public:
  MockAssociatedContent();
  ~MockAssociatedContent() override;

  void SetContentId(int id) { content_id_ = id; }

  void SetUrl(GURL url) { url_ = std::move(url); }

  // Overrides the origin derived from the url, as content whose url is only an
  // identifier (e.g. a workspace) does.
  void SetOrigin(url::Origin origin) { origin_ = std::move(origin); }

  void SetTextContent(std::string text_content) {
    text_content_ = std::move(text_content);
  }

  void SetIsVideo(bool is_video) { is_video_ = is_video; }

  // Overrides the content type GetContent gives, e.g. for a workspace. Also
  // seeds the cached content, as association gating reads the cache before
  // GetContent ever runs.
  void SetContentType(mojom::ContentType content_type) {
    content_type_ = content_type;
    set_cached_page_content(PageContent("", content_type));
  }

  void SetTitle(std::u16string title);

  // False makes it content that only offers tools, like an MCP server.
  void SetIsAttachableToTurn(bool is_attachable_to_turn) {
    is_attachable_to_turn_ = is_attachable_to_turn;
  }

  // Simulates the page registering or unregistering a tool.
  using AssociatedContentDelegate::NotifyContentToolsChanged;
  using AssociatedContentDelegate::RequestToolPermissionsReset;
  // Content attached again can be another object under the same uuid, as an
  // MCP server is.
  using AssociatedContentDelegate::set_uuid;

  // AssociatedContentDelegate:
  void GetContent(GetPageContentCallback callback) override;
  void OnNewPage(int64_t navigation_id) override;
  url::Origin GetOrigin() const override;
  bool IsAttachableToTurn() const override;

  MOCK_METHOD(void,
              GetStagedEntriesFromContent,
              (GetStagedEntriesCallback),
              (override));
  MOCK_METHOD(bool, HasOpenAIChatPermission, (), (const, override));
  MOCK_METHOD(void,
              GetScreenshots,
              (mojom::ConversationHandler::GetScreenshotsCallback),
              (override));
  MOCK_METHOD(void, GetContentTools, (GetContentToolsCallback), (override));
  MOCK_METHOD(void, OnAssociatedWithConversation, (), (override));
  MOCK_METHOD(void, OnGenerationLoopToolsFetched, (bool), (override));

  base::WeakPtr<AssociatedContentDelegate> GetWeakPtr() {
    return weak_ptr_factory_.GetWeakPtr();
  }

 private:
  std::string text_content_;
  bool is_video_ = false;
  bool is_attachable_to_turn_ = true;
  std::optional<mojom::ContentType> content_type_;
  std::optional<url::Origin> origin_;

  base::WeakPtrFactory<AssociatedContentDelegate> weak_ptr_factory_{this};
};

}  // namespace ai_chat

#endif  // BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_TEST_MOCK_ASSOCIATED_CONTENT_H_
