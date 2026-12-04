/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_RENDERER_AD_BLOCK_REPLACE_BODY_HANDLER_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_RENDERER_AD_BLOCK_REPLACE_BODY_HANDLER_H_

#include <string>

#include "base/functional/callback_forward.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "brave/components/body_sniffer/body_sniffer_url_loader.h"

class GURL;

namespace brave_shields {

// Applies the `$replace` rules the browser process put in
// URLResponseHead::brave_body_replace_rules to the response body. The handler
// does not decide which responses are rewritten; it only executes the rules
// it is given.
class AdBlockReplaceBodyHandler final : public body_sniffer::BodyHandler {
 public:
  // V8 is only available on the thread that owns an isolate.
  explicit AdBlockReplaceBodyHandler(
      scoped_refptr<base::SequencedTaskRunner> main_thread_task_runner);
  ~AdBlockReplaceBodyHandler() override;

  AdBlockReplaceBodyHandler(const AdBlockReplaceBodyHandler&) = delete;
  AdBlockReplaceBodyHandler& operator=(const AdBlockReplaceBodyHandler&) =
      delete;

  // body_sniffer::BodyHandler:
  bool OnRequest(network::ResourceRequest* request) override;
  bool ShouldProcess(const GURL& response_url,
                     network::mojom::URLResponseHead* response_head,
                     bool* defer) override;
  void OnBeforeSending() override;
  void OnComplete() override;
  Action OnBodyUpdated(const std::string& body, bool is_complete) override;
  bool IsTransformer() const override;
  void Transform(std::string body,
                 base::OnceCallback<void(std::string)> on_complete) override;
  void UpdateResponseHead(
      network::mojom::URLResponseHead* response_head) override;

 private:
  scoped_refptr<base::SequencedTaskRunner> main_thread_task_runner_;
  base::ListValue rules_;
  bool body_too_large_ = false;
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_RENDERER_AD_BLOCK_REPLACE_BODY_HANDLER_H_
