/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BODY_SNIFFER_BODY_SNIFFER_THROTTLE_H_
#define BRAVE_COMPONENTS_BODY_SNIFFER_BODY_SNIFFER_THROTTLE_H_

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "services/network/public/mojom/url_response_head.mojom-forward.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"

namespace body_sniffer {

class BodySnifferURLLoader;
class BodyHandler;
class BodyProducer;

// Experimental per-renderer limit. Consumers may retain the pipe past relay
// completion, so do not return a credit when the producer closes.
class PipeUpgradeBudget {
 public:
  enum class Result { kSmallOrUnknown = 0, kUpgrade = 1, kExhausted = 2 };

  Result Request(uint64_t length_hint) {
    if (length_hint <= 64 * 1024) {
      return Result::kSmallOrUnknown;
    }
    int remaining = remaining_.load();
    while (remaining > 0) {
      if (remaining_.compare_exchange_weak(remaining, remaining - 1)) {
        return Result::kUpgrade;
      }
    }
    return Result::kExhausted;
  }

 private:
  // 16 x (256 - 64) KiB = 3 MiB of extra capacity per renderer lifetime.
  std::atomic<int> remaining_{16};
};

// Base throttle used for implementing sniffing functionality
class BodySnifferThrottle final : public blink::URLLoaderThrottle {
 public:
  // |task_runner| is used to bind the right task runner for handling incoming
  // IPC in BodySnifferUrlLoader. |task_runner| is supposed to be bound to the
  // current sequence.
  explicit BodySnifferThrottle(
      scoped_refptr<base::SequencedTaskRunner> task_runner);

  ~BodySnifferThrottle() override;
  BodySnifferThrottle& operator=(const BodySnifferThrottle&) = delete;

  void SetBodyProducer(std::unique_ptr<BodyProducer> producer);
  void AddHandler(std::unique_ptr<BodyHandler> handler);

  // Local frame-script experiment. Other consumers keep the normal relay.
  struct DeliveryOptions {
    bool prefill;
    bool network_queue;
    int pipe_kib = 0;
    bool selective = false;
  };
  void SetDeliveryOptions(DeliveryOptions options) { delivery_ = options; }

  void Cancel();
  // Lets a handler fail the request with a specific error, e.g. from an async
  // Transform().
  void CancelWithError(int error_code);

  void Resume();

  base::WeakPtr<BodySnifferThrottle> GetWeakPtr();

 private:
  void WillStartRequest(network::ResourceRequest* request,
                        bool* defer) override;

  void WillProcessResponse(const GURL& response_url,
                           network::mojom::URLResponseHead* response_head,
                           bool* defer) override;

  void InterceptAndStartLoader(
      mojo::PendingRemote<network::mojom::URLLoader> new_remote,
      mojo::PendingReceiver<network::mojom::URLLoaderClient> new_receiver,
      BodySnifferURLLoader* loader,
      mojo::ScopedDataPipeConsumerHandle body);

  scoped_refptr<base::SequencedTaskRunner> task_runner_;
  std::unique_ptr<BodyProducer> producer_;
  std::vector<std::unique_ptr<BodyHandler>> body_handlers_;
  std::optional<DeliveryOptions> delivery_;

  base::WeakPtrFactory<BodySnifferThrottle> weak_factory_{this};
};

}  // namespace body_sniffer

#endif  // BRAVE_COMPONENTS_BODY_SNIFFER_BODY_SNIFFER_THROTTLE_H_
