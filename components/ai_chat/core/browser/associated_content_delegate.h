// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_ASSOCIATED_CONTENT_DELEGATE_H_
#define BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_ASSOCIATED_CONTENT_DELEGATE_H_

#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback_forward.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "brave/components/ai_chat/core/browser/tools/tool.h"
#include "brave/components/ai_chat/core/browser/types.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ai_chat {

struct PageContent {
  // Note: |content| is not sanitized for use in the backend. Run it through
  // |EngineConsumer::SanitizeInput| before sending it.
  std::string content = "";
  mojom::ContentType content_type = mojom::ContentType::PageContent;

  PageContent();
  PageContent(std::string content, mojom::ContentType content_type);

  PageContent(const PageContent&);
  PageContent(PageContent&&);
  PageContent& operator=(const PageContent&);
  PageContent& operator=(PageContent&&);

  bool operator==(const PageContent& other) const {
    return content == other.content && content_type == other.content_type;
  }
};

// |invalidation_token| is an optional parameter that will be passed back on
// the next call to |GetPageContent| so that the implementer may determine if
// the page content is static or if it needs to be fetched again. Most page
// content should be fetched again, but some pages are known to be static
// during their lifetime and may have expensive content fetching, e.g. videos
// with transcripts fetched over the network.
using GetPageContentCallback = base::OnceCallback<void(PageContent)>;

// TODO(petemill): consider making SearchQuerySummary generic (StagedEntries)
// or a list of ConversationTurn objects.
using GetStagedEntriesCallback = base::OnceCallback<void(
    const std::optional<std::vector<SearchQuerySummary>>& entries)>;

// TODO(https://github.com/brave/brave-browser/issues/45732): Move this to its
// own file and merge with AssociatedContentDriver.
// Supplements a conversation with associated page content
class AssociatedContentDelegate {
 public:
  class Observer : public base::CheckedObserver {
   public:
    ~Observer() override {}
    // Note: This is called from the destructor of the AssociatedContentDelegate
    // so it is not safe to call any virtual methods.
    virtual void OnDestroyed(AssociatedContentDelegate* delegate) {}
    virtual void OnRequestArchive(AssociatedContentDelegate* delegate) {}
    // The choices made about the content's tools no longer apply, e.g. an MCP
    // server moved to another endpoint, which may be another author's server.
    virtual void OnRequestToolPermissionsReset(
        AssociatedContentDelegate* delegate) {}
    virtual void OnNewPage(AssociatedContentDelegate* delegate) {}
    virtual void OnTitleChanged(AssociatedContentDelegate* delegate) {}
    virtual void OnToolsAttachedChanged(AssociatedContentDelegate* delegate) {}
    virtual void OnContentToolsChanged(AssociatedContentDelegate* delegate) {}
    // Whether the content can be used, or a notice about that, changed, e.g. a
    // server that it's from stopped responding.
    virtual void OnStatusChanged(AssociatedContentDelegate* delegate) {}
  };

  AssociatedContentDelegate();
  virtual ~AssociatedContentDelegate();

  // Implementer should fetch content from the "page" associated with this
  // conversation.
  // |is_video| lets the conversation know that the content is focused on
  // video content so that various UI language can be adapted.
  virtual void GetContent(GetPageContentCallback callback) = 0;

  // Get summarizer-key meta tag content from Brave Search SERP if exists and
  // use it to fetch search query and summary from Brave search chatllm
  // endpoint.
  virtual void GetStagedEntriesFromContent(GetStagedEntriesCallback callback);
  // Signifies whether the content has permission to open a conversation's UI
  // within the browser.
  virtual bool HasOpenAIChatPermission() const;
  virtual void GetScreenshots(
      mojom::ConversationHandler::GetScreenshotsCallback callback);

  // Fetches the current set of content tools from the content. The default
  // implementation calls |callback| with an empty list immediately.
  using GetContentToolsCallback =
      base::OnceCallback<void(std::vector<std::unique_ptr<Tool>>)>;
  virtual void GetContentTools(GetContentToolsCallback callback);

  // Called by AssociatedContentManager when this content is attached to a
  // conversation.
  virtual void OnAssociatedWithConversation() {}

  // Whether the content is sent with the turn it's attached to, as a page,
  // video or workspace is. Content that isn't, such as an MCP server, which
  // only offers tools, is never stored or sent as content, and stays when the
  // page content is cleared.
  virtual bool IsAttachableToTurn() const;

  // Adds the fields that only this type of content has to the
  // `mojom::AssociatedContent` that describes it to the UI.
  virtual void AddTypeSpecificFields(mojom::AssociatedContent& content) const {}

  // Called as a generation loop goes ahead with the tools fetched for it,
  // unless it was stopped while they were fetched. |offered_no_tools| is
  // whether the content was asked for its tools and had none.
  virtual void OnGenerationLoopToolsFetched(bool offered_no_tools) {}

  // The user dismissed the notice that the UI showed about the content, such
  // as that an answer was written without it.
  virtual void DismissNotice() {}

  base::WeakPtr<AssociatedContentDelegate> GetWeakPtr() {
    return weak_ptr_factory_.GetWeakPtr();
  }

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // Unique ID for the content. For browser Tab content, this should be
  // a navigation ID that's re-used during back navigations.
  int content_id() const { return content_id_; }
  const std::string& uuid() const { return uuid_; }

  const std::u16string& title() const { return title_; }
  const GURL& url() const { return url_; }

  // The origin the content's tools run in, which tool permissions are keyed
  // on. Defaults to the origin of |url()|; content whose |url()| is only an
  // identifier (and so has an opaque origin) must override this.
  virtual url::Origin GetOrigin() const;

  // Whether tools provided by this content are enabled for the LLM. This is
  // live-only state (it relies on the content's WebContents being live) and is
  // not persisted. Content is attached when it is first found to expose tools,
  // and can subsequently be overridden by the user.
  bool tools_attached() const { return tools_attached_; }
  // Notifies observers when the value changes.
  void set_tools_attached(bool tools_attached);

  // Get current cache of content, if available. Do not perform any fresh
  // fetch for the content.
  const PageContent& cached_page_content() const {
    return cached_page_content_;
  }

 protected:
  // Content has navigated
  virtual void OnNewPage(int64_t navigation_id);

  void NotifyContentToolsChanged();
  // Tells observers that the choices made about the content's tools no longer
  // apply. They learn of the tools again from NotifyContentToolsChanged().
  void RequestToolPermissionsReset();
  void NotifyStatusChanged();
  // Called as tools_attached() changes, before observers are told.
  virtual void DidChangeToolsAttached() {}

  void set_uuid(std::string uuid) { uuid_ = std::move(uuid); }
  void NotifyNewPage();
  void set_url(GURL url) { url_ = std::move(url); }
  void SetTitle(std::u16string title);
  void set_cached_page_content(PageContent page_content) {
    cached_page_content_ = std::move(page_content);
  }

 private:
  friend class MockAssociatedContent;
  friend class MockAssociatedContentDriver;

  int content_id_ = -1;

  std::string uuid_;
  base::ObserverList<Observer> observers_;

  std::u16string title_;
  GURL url_;
  PageContent cached_page_content_;
  bool tools_attached_ = false;

  base::WeakPtrFactory<AssociatedContentDelegate> weak_ptr_factory_{this};
};

}  // namespace ai_chat

#endif  // BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_ASSOCIATED_CONTENT_DELEGATE_H_
