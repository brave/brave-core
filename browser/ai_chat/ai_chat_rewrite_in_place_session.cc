// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/ai_chat_rewrite_in_place_session.h"

#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ref.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/dom/dom_node_id.h"

namespace ai_chat {

namespace {

class WebContentsEditor : public AIChatRewriteInPlaceSession::Editor {
 public:
  explicit WebContentsEditor(content::WebContents& web_contents)
      : web_contents_(web_contents) {}

  void Undo() override { web_contents_->Undo(); }
  void Replace(const std::u16string& text) override {
    web_contents_->Replace(text);
  }

 private:
  const raw_ref<content::WebContents> web_contents_;
};

// The editable element focused in `document`, if `document` is active and the
// focused frame of `web_contents`: that's where `WebContents::Undo()` and
// `WebContents::Replace()` write. Null otherwise.
blink::DOMNodeIdType GetFocusedFieldId(
    content::WebContents& web_contents,
    const content::WeakDocumentPtr& document) {
  content::RenderFrameHost* frame = document.AsRenderFrameHostIfValid();
  if (!frame || !frame->IsActive() || web_contents.GetFocusedFrame() != frame) {
    return blink::DOMNodeIdType();
  }
  return frame->GetFocusedDOMNodeId();
}

// Whether `field`, which is never null, is where `WebContents::Undo()` and
// `WebContents::Replace()` write.
bool IsFieldFocused(content::WebContents& web_contents,
                    const content::GlobalDOMNodeId& field) {
  return GetFocusedFieldId(web_contents, field.document) ==
         field.target_element_dom_id;
}

}  // namespace

// static
bool AIChatRewriteInPlaceSession::CanStart(
    content::WebContents& web_contents,
    const content::WeakDocumentPtr& document) {
  return !GetFocusedFieldId(web_contents, document).is_null();
}

// static
void AIChatRewriteInPlaceSession::Start(
    content::WebContents& web_contents,
    const content::WeakDocumentPtr& document,
    const std::string& selected_text,
    mojom::ActionType action_type,
    std::unique_ptr<EngineConsumer> engine,
    FailureCallback on_failure) {
  CHECK(engine);
  // Two sessions writing into the same tab would undo each other's text.
  web_contents.RemoveUserData(UserDataKey());
  // The field is the element focused at the start, which can differ from the
  // node the menu was opened on, such as a focused child of a `contenteditable`
  // element.
  blink::DOMNodeIdType field_id = GetFocusedFieldId(web_contents, document);
  CHECK(!field_id.is_null());

  CreateForWebContents(&web_contents,
                       content::GlobalDOMNodeId{document, field_id},
                       std::move(engine));
  FromWebContents(&web_contents)
      ->Generate(selected_text, action_type, std::move(on_failure));
}

AIChatRewriteInPlaceSession::AIChatRewriteInPlaceSession(
    content::WebContents* web_contents,
    const content::GlobalDOMNodeId& field,
    std::unique_ptr<EngineConsumer> engine)
    : content::WebContentsObserver(web_contents),
      content::WebContentsUserData<AIChatRewriteInPlaceSession>(*web_contents),
      field_(field),
      engine_(std::move(engine)),
      editor_(std::make_unique<WebContentsEditor>(*web_contents)) {}

AIChatRewriteInPlaceSession::~AIChatRewriteInPlaceSession() = default;

void AIChatRewriteInPlaceSession::SetEditorForTesting(
    std::unique_ptr<Editor> editor) {
  editor_ = std::move(editor);
}

void AIChatRewriteInPlaceSession::Generate(const std::string& selected_text,
                                           mojom::ActionType action_type,
                                           FailureCallback on_failure) {
  auto weak_this = weak_ptr_factory_.GetWeakPtr();
  // The engine can complete before returning, which deletes `this`.
  engine_->GenerateRewriteSuggestion(
      selected_text, action_type,
      BindParseRewriteReceivedData(base::BindRepeating(
          &AIChatRewriteInPlaceSession::OnTextReceived, weak_this)),
      base::BindOnce(&AIChatRewriteInPlaceSession::OnCompleted, weak_this,
                     std::move(on_failure)));
}

void AIChatRewriteInPlaceSession::OnFocusChangedInPage(
    const content::FocusedNodeDetails& details) {
  // The frame records its newly focused element before observers hear of it,
  // so the check already sees the element in `details`.
  EndIfFieldNotFocused();
}

void AIChatRewriteInPlaceSession::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  EndIfFieldNotFocused();
}

AIChatRewriteInPlaceSession::Editor*
AIChatRewriteInPlaceSession::GetEditorIfFieldFocused() {
  return IsFieldFocused(GetWebContents(), field_) ? editor_.get() : nullptr;
}

void AIChatRewriteInPlaceSession::OnTextReceived(const std::string& text) {
  Editor* editor = GetEditorIfFieldFocused();
  if (!editor) {
    End();
    return;
  }

  if (!accumulated_text_.empty()) {
    // Restore the selection that the previous chunk replaced.
    editor->Undo();
  }
  base::StrAppend(&accumulated_text_, {text});
  editor->Replace(base::UTF8ToUTF16(accumulated_text_));
}

void AIChatRewriteInPlaceSession::OnCompleted(
    FailureCallback on_failure,
    EngineConsumer::GenerationResult result) {
  // A failure restores the original text and reports the error, but only while
  // the field still has focus.
  Editor* editor = result.has_value() ? nullptr : GetEditorIfFieldFocused();
  bool restore = editor != nullptr;
  if (restore && !accumulated_text_.empty()) {
    editor->Undo();
  }
  End();
  if (restore) {
    std::move(on_failure).Run(result.error().api_error);
  }
}

void AIChatRewriteInPlaceSession::EndIfFieldNotFocused() {
  if (!IsFieldFocused(GetWebContents(), field_)) {
    End();
  }
}

void AIChatRewriteInPlaceSession::End() {
  // `engine_` may be running the callback that ended the session.
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(engine_));
  GetWebContents().RemoveUserData(UserDataKey());
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(AIChatRewriteInPlaceSession);

}  // namespace ai_chat
