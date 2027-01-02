/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_COMMON_CONTENT_HASH_BODY_HANDLER_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_COMMON_CONTENT_HASH_BODY_HANDLER_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "brave/components/body_sniffer/body_sniffer_url_loader.h"
#include "brave/components/brave_shields/core/common/content_hash_checker.mojom-shared.h"
#include "crypto/hash.h"
#include "url/gurl.h"

namespace body_sniffer {
class BodySnifferThrottle;
}  // namespace body_sniffer

namespace brave_shields {

// Content-aware resource blocking (CARB) body handler, shared by the renderer
// (frame scripts) and the browser (worker main scripts). A definite size or
// verified prefix miss can release an incomplete response unchanged.
class ContentHashBodyHandler : public body_sniffer::BodyHandler {
 public:
  struct CheckRequest {
    CheckRequest();
    CheckRequest(CheckRequest&&);
    CheckRequest& operator=(CheckRequest&&);
    ~CheckRequest();

    GURL url;
    std::array<uint8_t, crypto::hash::kSha256Size> sha256{};
    uint64_t size = 0;
    std::optional<std::string> devtools_request_id;
  };
  // `replacement` is set only for kReplace.
  using ResultCallback =
      base::OnceCallback<void(mojom::ContentHashAction action,
                              const std::optional<std::string>& replacement)>;
  // Repeating so it can own the connection to the checker for the handler's
  // lifetime; runs at most once.
  using CheckCallback = base::RepeatingCallback<void(CheckRequest request,
                                                     ResultCallback callback)>;
  // Reads the current filter synchronously. No per-request copy or borrowed
  // reference to a mapping that might be replaced while the body arrives.
  using MayMatchSize = bool (*)(uint64_t size);
  using MayMatchPrefix = bool (*)(std::string_view body);

  // `histogram_prefix` names the Result, HashTime and CheckTime histograms.
  ContentHashBodyHandler(
      base::WeakPtr<body_sniffer::BodySnifferThrottle> throttle,
      CheckCallback check,
      uint64_t max_size,
      MayMatchSize may_match_size,
      std::string_view histogram_prefix,
      MayMatchPrefix may_match_prefix = nullptr);
  ~ContentHashBodyHandler() override;

  // body_sniffer::BodyHandler:
  bool OnRequest(network::ResourceRequest* request) override;
  bool ShouldProcess(const GURL& response_url,
                     network::mojom::URLResponseHead* response_head,
                     bool* defer) override;
  void OnBeforeSending() override;
  void OnComplete() override {}
  Action OnBodyUpdated(const std::string& body, bool is_complete) override;
  bool IsTransformer() const override;
  void Transform(std::string body,
                 base::OnceCallback<void(std::string)> on_complete) override;
  void UpdateResponseHead(
      network::mojom::URLResponseHead* response_head) override {}

 private:
  void OnChecked(std::string body,
                 base::OnceCallback<void(std::string)> on_complete,
                 base::TimeTicks check_start,
                 mojom::ContentHashAction action,
                 const std::optional<std::string>& replacement);

  base::WeakPtr<body_sniffer::BodySnifferThrottle> throttle_;
  const CheckCallback check_;
  const uint64_t max_size_;
  const MayMatchSize may_match_size_;
  MayMatchPrefix may_match_prefix_;
  base::TimeTicks hold_start_;
  size_t held_bytes_ = 0;
  bool prefix_miss_ = false;
  const std::string histogram_prefix_;
  GURL url_;
  std::optional<std::string> devtools_request_id_;
  // Cleared to forward unmodified bytes without scheduling Transform().
  bool hold_body_ = true;

  base::WeakPtrFactory<ContentHashBodyHandler> weak_factory_{this};
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_COMMON_CONTENT_HASH_BODY_HANDLER_H_
