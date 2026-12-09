/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/api_request_helper/sse_parser.h"

#include <utility>

#include "base/check.h"
#include "base/functional/callback_helpers.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/trace_event/trace_event.h"
#include "brave/components/api_request_helper/utils.h"

namespace api_request_helper {

namespace {
constexpr std::string_view kDataPrefix = "data:";
// A line with just the field name has an empty value.
constexpr std::string_view kDataField =
    kDataPrefix.substr(0, kDataPrefix.size() - 1);
constexpr std::string_view kUtf8Bom = "\xEF\xBB\xBF";
}  // namespace

SSEParser::SSEParser(scoped_refptr<base::SequencedTaskRunner> task_runner,
                     base::RepeatingCallback<void(ValueOrError)> on_event)
    : task_runner_(std::move(task_runner)), on_event_(std::move(on_event)) {}

SSEParser::~SSEParser() = default;

void SSEParser::Process(std::string_view chunk) {
  if (chunk.empty()) {
    return;
  }

  std::string stream_start;
  if (at_stream_start_) {
    // A BOM may be split across chunks, so hold back a prefix of one.
    stream_start = base::StrCat({line_buffer_, chunk});
    if (stream_start.size() < kUtf8Bom.size() &&
        kUtf8Bom.starts_with(stream_start)) {
      line_buffer_ = std::move(stream_start);
      return;
    }
    line_buffer_.clear();
    at_stream_start_ = false;
    chunk = stream_start;
    if (chunk.starts_with(kUtf8Bom)) {
      chunk.remove_prefix(kUtf8Bom.size());
    }
  }

  if (skip_leading_lf_ && chunk.starts_with('\n')) {
    chunk.remove_prefix(1);
  }
  skip_leading_lf_ = false;

  size_t pos;
  while ((pos = chunk.find_first_of("\r\n")) != std::string_view::npos) {
    const std::string_view line = chunk.substr(0, pos);
    if (line_buffer_.empty()) {
      ProcessLine(line);
    } else {
      line_buffer_.append(line);
      ProcessLine(line_buffer_);
      line_buffer_.clear();
    }

    chunk.remove_prefix(pos);
    // A CR ending the chunk may be the first half of a CRLF.
    skip_leading_lf_ = chunk == "\r";
    chunk.remove_prefix(chunk.starts_with("\r\n") ? 2 : 1);
  }
  line_buffer_.append(chunk);
}

void SSEParser::Clear() {
  line_buffer_.clear();
  data_buffer_.clear();
  skip_leading_lf_ = false;
  at_stream_start_ = true;
  weak_ptr_factory_.InvalidateWeakPtrs();
}

void SSEParser::RunAfterPendingEvents(base::OnceClosure callback) {
  // Each event's parse, like this no-op, is posted to `task_runner_` with a
  // reply. Once its task has run, a reply is posted to the default task runner
  // of the sequence that posted it, which runs replies in posting order. As
  // `task_runner_` is sequenced, this no-op runs after every parse already
  // posted, so its reply runs after theirs.
  task_runner_->PostTaskAndReply(
      FROM_HERE, base::DoNothing(),
      base::BindOnce(&SSEParser::RunCallback, weak_ptr_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void SSEParser::ProcessLine(std::string_view line) {
  if (line.empty()) {
    DispatchEvent();
    return;
  }

  if (auto value = base::RemovePrefix(line, kDataPrefix)) {
    data_buffer_.append(base::RemovePrefix(*value, " ").value_or(*value));
  } else if (line != kDataField) {
    // Comments and other fields.
    return;
  }
  data_buffer_.push_back('\n');
}

void SSEParser::DispatchEvent() {
  if (data_buffer_.empty()) {
    return;
  }
  std::string data = std::exchange(data_buffer_, {});
  // Drop the "\n" that follows the last value.
  data.pop_back();

  if (!base::TrimWhitespaceASCII(data, base::TRIM_LEADING).starts_with('{')) {
    return;
  }

  ParseJsonInWorkerTaskRunner(
      std::move(data), task_runner_.get(),
      base::BindOnce(&SSEParser::OnJsonParsed, weak_ptr_factory_.GetWeakPtr()));
}

void SSEParser::OnJsonParsed(ValueOrError result) {
  TRACE_EVENT0("brave", "APIRequestHelper_ParseSSECallback");
  DCHECK(on_event_);
  // May delete `this`.
  on_event_.Run(std::move(result));
}

void SSEParser::RunCallback(base::OnceClosure callback) {
  std::move(callback).Run();
}

}  // namespace api_request_helper
