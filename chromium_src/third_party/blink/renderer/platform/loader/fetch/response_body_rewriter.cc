/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "third_party/blink/renderer/platform/loader/fetch/response_body_rewriter.h"

#include <optional>
#include <string>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/string_view_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "brave/components/brave_shields/content/renderer/response_body_rewriter.h"
#include "mojo/public/cpp/system/data_pipe_drainer.h"
#include "mojo/public/cpp/system/simple_watcher.h"

namespace blink {

namespace {

constexpr uint32_t kOutputPipeCapacity = 512 * 1024;

constexpr size_t kMaxBodySize = 10 * 1024 * 1024;

// Self-owned. Drains |source| into memory, rewrites it, then writes the result
// into |producer| (honoring back pressure) and deletes itself.
class ResponseBodyRewriter final : public mojo::DataPipeDrainer::Client {
 public:
  ResponseBodyRewriter(base::ListValue rules,
                       mojo::ScopedDataPipeConsumerHandle source,
                       mojo::ScopedDataPipeProducerHandle producer)
      : rules_(std::move(rules)),
        producer_(std::move(producer)),
        writer_watcher_(FROM_HERE,
                        mojo::SimpleWatcher::ArmingPolicy::MANUAL,
                        base::SequencedTaskRunner::GetCurrentDefault()),
        drainer_(this, std::move(source)) {}

  // mojo::DataPipeDrainer::Client:
  void OnDataAvailable(base::span<const uint8_t> data) override {
    buffer_.append(base::as_string_view(data));
  }

  void OnDataComplete() override {
    if (buffer_.size() <= kMaxBodySize) {
      if (std::optional<std::string> rewritten =
              brave_shields::RewriteResponseBody(rules_, buffer_)) {
        buffer_ = std::move(*rewritten);
      }
    }
    writer_watcher_.Watch(producer_.get(), MOJO_HANDLE_SIGNAL_WRITABLE,
                          base::BindRepeating(&ResponseBodyRewriter::OnWritable,
                                              base::Unretained(this)));
    OnWritable(MOJO_RESULT_OK);
  }

 private:
  void OnWritable(MojoResult) {
    while (offset_ < buffer_.size()) {
      size_t written = 0;
      MojoResult result =
          producer_->WriteData(base::as_byte_span(buffer_).subspan(offset_),
                               MOJO_WRITE_DATA_FLAG_NONE, written);
      if (result == MOJO_RESULT_SHOULD_WAIT) {
        writer_watcher_.ArmOrNotify();
        return;
      }
      if (result != MOJO_RESULT_OK) {
        break;  // The consumer went away.
      }
      offset_ += written;
    }
    // Closing the producer signals the end of the body to the consumer.
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE, this);
  }

  const base::ListValue rules_;
  std::string buffer_;
  size_t offset_ = 0;
  mojo::ScopedDataPipeProducerHandle producer_;
  mojo::SimpleWatcher writer_watcher_;
  mojo::DataPipeDrainer drainer_;
};

}  // namespace

mojo::ScopedDataPipeConsumerHandle MaybeRewriteResponseBody(
    const base::ListValue& rules,
    mojo::ScopedDataPipeConsumerHandle body) {
  if (!body.is_valid() || rules.empty()) {
    return body;
  }

  mojo::ScopedDataPipeProducerHandle producer;
  mojo::ScopedDataPipeConsumerHandle consumer;
  if (mojo::CreateDataPipe(kOutputPipeCapacity, producer, consumer) !=
      MOJO_RESULT_OK) {
    return body;
  }
  new ResponseBodyRewriter(rules.Clone(), std::move(body), std::move(producer));
  return consumer;
}

}  // namespace blink
