// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_AI_CHAT_AI_CHAT_REWRITE_IN_PLACE_SESSION_H_
#define BRAVE_BROWSER_AI_CHAT_AI_CHAT_REWRITE_IN_PLACE_SESSION_H_

#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "brave/components/ai_chat/core/browser/engine/engine_consumer.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "content/public/browser/global_dom_node_id.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

namespace ai_chat {

// Streams a rewrite of the selected text into the editable field that has focus
// in the document a context menu was opened on. Each chunk undoes the previous
// one and replaces the selection with the whole text so far.
//
// `WebContents::Undo()` and `WebContents::Replace()` act on whichever frame and
// element have focus when they run. So before each write the session checks
// that the field it started in, in the same document, still has focus. When it
// doesn't, the session ends: later chunks are dropped, and the text already
// written stays because an `Undo()` can't be aimed at the field either.
class AIChatRewriteInPlaceSession
    : public content::WebContentsObserver,
      public content::WebContentsUserData<AIChatRewriteInPlaceSession> {
 public:
  // Writes to whatever has focus in the page. Tests replace it to see the
  // writes.
  class Editor {
   public:
    virtual ~Editor() = default;
    virtual void Undo() = 0;
    virtual void Replace(const std::u16string& text) = 0;
  };

  // Run when the request fails, after the field's original text is restored.
  // Not run if the field has lost focus by then: the error is dropped, along
  // with the `Undo()`.
  using FailureCallback = base::OnceCallback<void(mojom::APIError)>;

  // Whether a rewrite can start in `document`, the document a context menu was
  // opened on: it must be active and the focused frame of `web_contents`, with
  // an editable element focused.
  static bool CanStart(content::WebContents& web_contents,
                       const content::WeakDocumentPtr& document);

  // Ends any session running in `web_contents`, then asks `engine` to rewrite
  // `selected_text` into the editable element focused in `document`.
  // `CanStart()` must be true.
  static void Start(content::WebContents& web_contents,
                    const content::WeakDocumentPtr& document,
                    const std::string& selected_text,
                    mojom::ActionType action_type,
                    std::unique_ptr<EngineConsumer> engine,
                    FailureCallback on_failure);

  AIChatRewriteInPlaceSession(const AIChatRewriteInPlaceSession&) = delete;
  AIChatRewriteInPlaceSession& operator=(const AIChatRewriteInPlaceSession&) =
      delete;
  ~AIChatRewriteInPlaceSession() override;

  void SetEditorForTesting(std::unique_ptr<Editor> editor);

 private:
  friend class content::WebContentsUserData<AIChatRewriteInPlaceSession>;

  AIChatRewriteInPlaceSession(content::WebContents* web_contents,
                              const content::GlobalDOMNodeId& field,
                              std::unique_ptr<EngineConsumer> engine);

  // Asks `engine_` for the rewrite. May delete `this`.
  void Generate(const std::string& selected_text,
                mojom::ActionType action_type,
                FailureCallback on_failure);

  // content::WebContentsObserver:
  // These end the session as soon as the field loses focus, only to cancel the
  // request early. The check before each write is what keeps writes out of
  // other fields.
  void OnFocusChangedInPage(
      const content::FocusedNodeDetails& details) override;
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;

  // The only way to `editor_`, so that no write skips the focus check.
  Editor* GetEditorIfFieldFocused();

  void OnTextReceived(const std::string& text);
  void OnCompleted(FailureCallback on_failure,
                   EngineConsumer::GenerationResult result);

  // Ends the session if `field_` lost focus. May delete `this`.
  void EndIfFieldNotFocused();
  // Deletes `this`.
  void End();

  const content::GlobalDOMNodeId field_;
  std::unique_ptr<EngineConsumer> engine_;
  std::unique_ptr<Editor> editor_;
  std::string accumulated_text_;
  base::WeakPtrFactory<AIChatRewriteInPlaceSession> weak_ptr_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace ai_chat

#endif  // BRAVE_BROWSER_AI_CHAT_AI_CHAT_REWRITE_IN_PLACE_SESSION_H_
