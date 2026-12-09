/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/components/api_request_helper/api_request_helper.h"

#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/debug/alias.h"
#include "base/debug/dump_without_crashing.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/metrics/histogram_functions.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/elapsed_timer.h"
#include "base/trace_event/trace_event.h"
#include "brave/components/api_request_helper/utils.h"
#include "net/base/load_flags.h"
#include "net/base/net_errors.h"
#include "net/http/http_response_headers.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl_debug.h"
#include "url/origin.h"

namespace api_request_helper {

namespace {

const unsigned int kRetriesCountOnNetworkChange = 1;

bool IsSuccessCode(int response_code) {
  return response_code >= 200 && response_code <= 299;
}

scoped_refptr<base::SequencedTaskRunner> MakeDecoderTaskRunner() {
  return base::ThreadPool::CreateSequencedTaskRunner(
      {base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN});
}

base::flat_map<std::string, std::string> ToHeaderMap(
    const net::HttpResponseHeaders* headers_list) {
  base::flat_map<std::string, std::string> headers;
  if (headers_list) {
    size_t header_iter = 0;
    std::string key;
    std::string value;
    while (headers_list->EnumerateHeaderLines(&header_iter, &key, &value)) {
      headers[base::ToLowerASCII(key)] = value;
    }
  }
  return headers;
}

APIRequestResult MakeAPIRequestResult(
    const net::HttpResponseHeaders* headers_list,
    int error_code,
    GURL final_url) {
  auto response_code = -1;
  base::flat_map<std::string, std::string> headers = ToHeaderMap(headers_list);
  if (headers_list) {
    response_code = headers_list->response_code();
    DVLOG(1) << "Response code: " << response_code;
    for (const auto& [key, value] : headers) {
      DVLOG(2) << "< " << key << ": " << value;
    }
  }

  return APIRequestResult(response_code, base::Value(), std::move(headers),
                          error_code, std::move(final_url));
}

APIRequestResult ToAPIRequestResult(
    std::unique_ptr<network::SimpleURLLoader> loader) {
  const network::mojom::URLResponseHead* response_info = loader->ResponseInfo();
  return MakeAPIRequestResult(
      response_info ? response_info->headers.get() : nullptr,
      loader->NetError(), loader->GetFinalURL());
}

// A helper class to measure performance of the callback.
class ScopedPerfTracker {
 public:
  explicit ScopedPerfTracker(const char* uma_name) : uma_name_(uma_name) {}

  ~ScopedPerfTracker() {
    if (timer_.is_supported()) {
      base::UmaHistogramMediumTimes(uma_name_, timer_.Elapsed());
    }
  }

 private:
  raw_ptr<const char> uma_name_;
  base::ElapsedThreadTimer timer_;
};

}  // namespace

APIRequestResult::APIRequestResult() = default;
APIRequestResult::APIRequestResult(
    int response_code,
    base::Value value_body,
    base::flat_map<std::string, std::string> headers,
    int error_code,
    GURL final_url)
    : response_code_(response_code),
      value_body_(std::move(value_body)),
      headers_(std::move(headers)),
      error_code_(error_code),
      final_url_(std::move(final_url)) {}
APIRequestResult::APIRequestResult(APIRequestResult&&) = default;
APIRequestResult& APIRequestResult::operator=(APIRequestResult&&) = default;
APIRequestResult::~APIRequestResult() = default;

bool APIRequestResult::operator==(const APIRequestResult& other) const {
  auto tied = [](auto& v) {
    return std::tie(v.response_code_, v.value_body_, v.headers_, v.error_code_,
                    v.final_url_);
  };
  return tied(*this) == tied(other);
}

bool APIRequestResult::Is2XXResponseCode() const {
  return IsSuccessCode(response_code_);
}

bool APIRequestResult::IsResponseCodeValid() const {
  return response_code_ >= 100 && response_code_ <= 599;
}

base::Value APIRequestResult::TakeBody() && {
  return std::move(value_body_);
}

std::string APIRequestResult::SerializeBodyToString() const {
  if (value_body_.is_none()) {
    return std::string();
  }
  std::string safe_json;
  if (!base::JSONWriter::Write(value_body_, &safe_json)) {
    VLOG(1) << "Response validation error: Encoding error";
  }

  return safe_json;
}

ResponseStartedInfo::ResponseStartedInfo() = default;
ResponseStartedInfo::ResponseStartedInfo(const ResponseStartedInfo&) = default;
ResponseStartedInfo& ResponseStartedInfo::operator=(
    const ResponseStartedInfo&) = default;
ResponseStartedInfo::ResponseStartedInfo(ResponseStartedInfo&&) noexcept =
    default;
ResponseStartedInfo& ResponseStartedInfo::operator=(
    ResponseStartedInfo&&) noexcept = default;
ResponseStartedInfo::~ResponseStartedInfo() = default;

APIRequestHelper::APIRequestHelper(
    net::NetworkTrafficAnnotationTag annotation_tag,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory)
    : annotation_tag_(annotation_tag),
      url_loader_factory_(url_loader_factory),
      task_runner_(MakeDecoderTaskRunner()) {}

APIRequestHelper::~APIRequestHelper() = default;

APIRequestHelper::Ticket APIRequestHelper::Request(
    const std::string& method,
    const GURL& url,
    const std::string& payload,
    const std::string& payload_content_type,
    ResultCallback callback,
    const base::flat_map<std::string, std::string>& headers,
    const APIRequestOptions& request_options,
    ResponseConversionCallback conversion_callback) {
  auto ticket_and_handler = CreateRequestURLLoaderHandler(
      method, url, payload, payload_content_type, request_options, headers,
      std::move(callback));
  auto* handler = ticket_and_handler.second;

  if (request_options.max_body_size) {
    handler->url_loader_->DownloadToString(
        url_loader_factory_.get(),
        base::BindOnce(&APIRequestHelper::URLLoaderHandler::OnResponse,
                       handler->GetWeakPtr(), std::move(conversion_callback)),
        *request_options.max_body_size);
  } else {
    handler->url_loader_->DownloadToStringOfUnboundedSizeUntilCrashAndDie(
        url_loader_factory_.get(),
        base::BindOnce(&APIRequestHelper::URLLoaderHandler::OnResponse,
                       handler->GetWeakPtr(), std::move(conversion_callback)));
  }

  return ticket_and_handler.first;
}

APIRequestHelper::Ticket APIRequestHelper::RequestSSE(
    const std::string& method,
    const GURL& url,
    const std::string& payload,
    const std::string& payload_content_type,
    DataReceivedCallback data_received_callback,
    ResultCallback result_callback,
    const base::flat_map<std::string, std::string>& headers,
    const APIRequestOptions& request_options) {
  return RequestSSE(method, url, payload, payload_content_type,
                    std::move(data_received_callback),
                    std::move(result_callback), headers, request_options,
                    base::NullCallback());
}

APIRequestHelper::Ticket APIRequestHelper::RequestSSE(
    const std::string& method,
    const GURL& url,
    const std::string& payload,
    const std::string& payload_content_type,
    DataReceivedCallback data_received_callback,
    ResultCallback result_callback,
    const base::flat_map<std::string, std::string>& headers,
    const APIRequestOptions& request_options,
    ResponseStartedCallback response_started_callback) {
  auto ticket_and_handler = CreateRequestURLLoaderHandler(
      method, url, payload, payload_content_type, request_options, headers,
      std::move(result_callback));
  auto* handler = ticket_and_handler.second;

  // Set streaming data callback
  handler->data_received_callback_ = std::move(data_received_callback);

  handler->response_started_callback_ = std::move(response_started_callback);

  handler->max_body_size_ = request_options.max_body_size.value_or(
      network::SimpleURLLoader::kMaxBoundedStringDownloadSize);

  handler->url_loader_->DownloadAsStream(url_loader_factory_.get(), handler);
  return ticket_and_handler.first;
}

void APIRequestHelper::DeleteAndSendResult(Ticket ticket,
                                           ResultCallback callback,
                                           APIRequestResult result) {
  Cancel(ticket);
  std::move(callback).Run(std::move(result));
}

void APIRequestHelper::Cancel(const Ticket& ticket) {
  url_loaders_.erase(ticket);
}

void APIRequestHelper::CancelAll() {
  url_loaders_.clear();
}

std::pair<APIRequestHelper::Ticket, APIRequestHelper::URLLoaderHandler*>
APIRequestHelper::CreateURLLoaderHandler(
    const std::string& method,
    const GURL& url,
    const std::string& payload,
    const std::string& payload_content_type,
    bool auto_retry_on_network_change,
    bool enable_cache,
    bool allow_http_error_result,
    const base::flat_map<std::string, std::string>& headers) {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->load_flags = net::LOAD_DO_NOT_SAVE_COOKIES;
  if (!enable_cache) {
    request->load_flags =
        request->load_flags | net::LOAD_BYPASS_CACHE | net::LOAD_DISABLE_CACHE;
  }

  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  if (!method.empty()) {
    request->method = method;
  }

  DVLOG(4) << method << " " << url.spec();

  if (!headers.empty()) {
    for (auto entry : headers) {
      DVLOG(4) << "> " << entry.first << ": " << entry.second;
      request->headers.SetHeader(entry.first, entry.second);
    }
  }

  if (!payload.empty()) {
    DVLOG(4) << "Payload type " << payload_content_type << ":";
    DVLOG(4) << payload;
  }

  auto url_loader =
      network::SimpleURLLoader::Create(std::move(request), annotation_tag_);
  if (!payload.empty()) {
    url_loader->AttachStringForUpload(payload, payload_content_type);
  }
  url_loader->SetRetryOptions(
      kRetriesCountOnNetworkChange,
      auto_retry_on_network_change
          ? network::SimpleURLLoader::RetryMode::RETRY_ON_NETWORK_CHANGE
          : network::SimpleURLLoader::RetryMode::RETRY_NEVER);
  url_loader->SetAllowHttpErrorResults(allow_http_error_result);

  auto loader_wrapper_handler =
      std::make_unique<URLLoaderHandler>(this, task_runner_);
  loader_wrapper_handler->RegisterURLLoader(std::move(url_loader));

  auto iter = url_loaders_.insert(
      url_loaders_.begin(),
      std::make_pair(next_ticket_id_++, std::move(loader_wrapper_handler)));

  return std::make_pair(iter->first, iter->second.get());
}

std::pair<APIRequestHelper::Ticket, APIRequestHelper::URLLoaderHandler*>
APIRequestHelper::CreateRequestURLLoaderHandler(
    const std::string& method,
    const GURL& url,
    const std::string& payload,
    const std::string& payload_content_type,
    const APIRequestOptions& request_options,
    const base::flat_map<std::string, std::string>& headers,
    ResultCallback result_callback) {
  auto ticket_and_handler = CreateURLLoaderHandler(
      method, url, payload, payload_content_type,
      request_options.auto_retry_on_network_change,
      request_options.enable_cache, true /* allow_http_error_result*/, headers);
  auto* handler = ticket_and_handler.second;

  handler->result_callback_ = base::BindOnce(
      &APIRequestHelper::DeleteAndSendResult, weak_ptr_factory_.GetWeakPtr(),
      ticket_and_handler.first, std::move(result_callback));
  if (request_options.timeout) {
    handler->url_loader_->SetTimeoutDuration(request_options.timeout.value());
  }
  if (request_options.same_origin_redirects_only) {
    handler->url_loader_->SetOnRedirectCallback(
        base::BindRepeating(&APIRequestHelper::URLLoaderHandler::OnRedirect,
                            handler->GetWeakPtr()));
  }
  return ticket_and_handler;
}

APIRequestHelper::URLLoaderHandler::URLLoaderHandler(
    APIRequestHelper* api_request_helper,
    scoped_refptr<base::SequencedTaskRunner> task_runner)
    : api_request_helper_(api_request_helper),
      sse_parser_(task_runner,
                  base::BindRepeating(&URLLoaderHandler::OnSSEValueReceived,
                                      base::Unretained(this))),
      task_runner_(std::move(task_runner)) {}
APIRequestHelper::URLLoaderHandler::~URLLoaderHandler() = default;

void APIRequestHelper::URLLoaderHandler::RegisterURLLoader(
    std::unique_ptr<network::SimpleURLLoader> loader) {
  url_loader_ = std::move(loader);

  auto on_response_start =
      [](base::WeakPtr<APIRequestHelper::URLLoaderHandler> handler,
         const GURL& final_url,
         const network::mojom::URLResponseHead& response_head) {
        if (handler) {
          handler->final_url_ = final_url;
          handler->response_headers_ = response_head.headers;
          if (response_head.mime_type == "text/event-stream") {
            handler->is_sse_ = true;
          }
          if (response_head.headers) {
            const auto code = response_head.headers->response_code();
            handler->is_response_fail_and_json_ =
                !IsSuccessCode(code) &&
                response_head.mime_type == "application/json";
          }
          if (handler->response_started_callback_) {
            ResponseStartedInfo info;
            info.final_url = final_url;
            info.content_length = response_head.content_length;
            info.mime_type = response_head.mime_type;
            info.headers = ToHeaderMap(response_head.headers.get());
            std::move(handler->response_started_callback_).Run(info);
          }
        }
      };

  url_loader_->SetOnResponseStartedCallback(base::BindOnce(
      std::move(on_response_start), weak_ptr_factory_.GetWeakPtr()));
}

base::WeakPtr<APIRequestHelper::URLLoaderHandler>
APIRequestHelper::URLLoaderHandler::GetWeakPtr() {
  return weak_ptr_factory_.GetWeakPtr();
}

void APIRequestHelper::URLLoaderHandler::send_sse_data_for_testing(
    std::string_view string_piece,
    bool is_sse,
    DataReceivedCallback callback) {
  is_sse_ = is_sse;
  data_received_callback_ = std::move(callback);
  OnDataReceived(string_piece, base::BindOnce([]() {}));
}

void APIRequestHelper::URLLoaderHandler::ParseJsonImpl(
    std::string json,
    base::OnceCallback<void(ValueOrError)> callback) {
  ParseJsonInWorkerTaskRunner(std::move(json), task_runner_.get(),
                              std::move(callback));
}

void APIRequestHelper::URLLoaderHandler::OnDataReceived(
    std::string_view string_piece,
    base::OnceClosure resume) {
  DVLOG(2) << "[[" << __func__ << "]]" << " Chunk received";
  if (max_body_size_) {
    const size_t bytes_that_fit = *max_body_size_ - body_bytes_received_;
    if (string_piece.size() > bytes_that_fit) {
      if (is_sse_) {
        // So that every event within the limit is delivered.
        sse_parser_.Process(string_piece.substr(0, bytes_that_fit));
      }
      // Matches the error SimpleURLLoader reports for `Request()`.
      Abort(net::ERR_INSUFFICIENT_RESOURCES, response_headers_.get(),
            final_url_);
      return;
    }
    body_bytes_received_ += string_piece.size();
  }
  if (is_sse_) {
    sse_parser_.Process(string_piece);
  } else {
    DVLOG(4) << "Chunk content: \n" << string_piece;
    TRACE_EVENT0("brave", "APIRequestHelper_OnDataReceivedNoSSE");
    ScopedPerfTracker tracker("Brave.APIRequestHelper.OnDataReceivedNoSSE");
    if (MaybeAppendToErrorBodyBuffer(string_piece)) {
      std::move(resume).Run();
      return;
    }
    // May delete `this` and the loader, after which `resume` does nothing.
    data_received_callback_.Run(base::Value(string_piece));
  }
  // Get next chunk
  // TODO(petemill): Consider waiting until Parsing finishes to resume,
  // rather than queueing a parse per event. Perhaps also provide the |resume|
  // closure to the consumer so that we can be notified when ready for the next
  // chunk and not overwhelm e.g. the UI.
  std::move(resume).Run();
}

void APIRequestHelper::URLLoaderHandler::OnComplete(bool success) {
  DCHECK(result_callback_);
  VLOG(1) << "[[" << __func__ << "]]"
          << " Response completed\n";

  if (MaybeParseErrorBody()) {
    return;
  }

  if (is_sse_) {
    // Sends the result once the events still being parsed are delivered.
    sse_parser_.RunAfterPendingEvents(
        base::BindOnce(&URLLoaderHandler::SendResult, GetWeakPtr()));
    return;
  }

  SendResult();
}

void APIRequestHelper::URLLoaderHandler::OnRetry(
    base::OnceClosure start_retry) {
  // Also drops the abandoned attempt's events that are still being parsed.
  sse_parser_.Clear();
  body_bytes_received_ = 0;
  std::move(start_retry).Run();
  // We assume that a consumer of APIRequestHelper doesn't
  // care about discarding partial responses received so far
  // before a retry, especially if it's SSE. If this assumption
  // becomes incorrect, perhaps that caller should make the request
  // directly, or APIRequestHelper could accept a callback, or move
  // to an observer model.
}

void APIRequestHelper::URLLoaderHandler::OnResponse(
    ResponseConversionCallback conversion_callback,
    std::optional<std::string> response_body) {
  VLOG(1) << "[[" << __func__ << "]]"
          << " Response received\n";
  DCHECK(result_callback_);
  APIRequestResult result = ToAPIRequestResult(std::move(url_loader_));

  if (!response_body) {
    std::move(result_callback_).Run(std::move(result));
    return;
  }
  auto& raw_body = *response_body;
  if (conversion_callback) {
    auto converted_body = std::move(conversion_callback).Run(raw_body);
    if (!converted_body) {
      result.response_code_ = 422;
      std::move(result_callback_).Run(std::move(result));
      return;
    }
    raw_body = converted_body.value();
  }

  ParseJsonImpl(
      std::move(raw_body),
      base::BindOnce(&APIRequestHelper::URLLoaderHandler::OnParseJsonResponse,
                     GetWeakPtr(), std::move(result)));
}

void APIRequestHelper::URLLoaderHandler::OnParseJsonResponse(
    APIRequestResult result,
    ValueOrError result_value) {
  TRACE_EVENT1("brave", "APIRequestHelper_ProcessResultOnUI", "url",
               result.final_url().spec());
  ScopedPerfTracker tracker("Brave.APIRequestHelper.ProcessResultOnUI");
  // TODO(petemill): Simplify by combining OnParseJsonResponse with the Json
  // response handler in ParseSSE.
  if (!result_value.has_value()) {
    VLOG(1) << "Response validation error:" << result_value.error();
    if (result_value.error().starts_with("trailing comma")) {
      // Rust parser returns the trailing comma error. Log the
      // urls and send a crash dump to find where trailing commas
      // could still be used.
      DEBUG_ALIAS_FOR_GURL(url_alias, result.final_url());
      DEBUG_ALIAS_FOR_CSTR(result_str, result_value.error().c_str(), 1024);
      base::debug::DumpWithoutCrashing();
    }
    std::move(result_callback_).Run(std::move(result));
    return;
  }
  if (!result_value.value().is_dict() && !result_value.value().is_list()) {
    VLOG(1) << "Response validation error: Invalid top-level type";
    std::move(result_callback_).Run(std::move(result));
    return;
  }

  VLOG(2) << "Response validation successful";
  result.value_body_ = std::move(result_value.value());
  std::move(result_callback_).Run(std::move(result));
}

bool APIRequestHelper::URLLoaderHandler::MaybeAppendToErrorBodyBuffer(
    std::string_view string_piece) {
  if (!is_response_fail_and_json_.value_or(false)) {
    return false;
  }
  error_body_buffer_.append(string_piece);
  return true;
}

bool APIRequestHelper::URLLoaderHandler::MaybeParseErrorBody() {
  if (error_body_buffer_.empty()) {
    return false;
  }
  ParseJsonImpl(
      std::move(error_body_buffer_),
      base::BindOnce(&APIRequestHelper::URLLoaderHandler::OnParseErrorBody,
                     GetWeakPtr()));
  return true;
}

void APIRequestHelper::URLLoaderHandler::OnRedirect(
    const GURL& url_before_redirect,
    const net::RedirectInfo& redirect_info,
    const network::mojom::URLResponseHead& response_head,
    std::vector<std::string>* removed_headers) {
  if (url::IsSameOriginWith(url_before_redirect, redirect_info.new_url)) {
    return;
  }
  Abort(net::ERR_UNSAFE_REDIRECT, response_head.headers.get(),
        redirect_info.new_url);
}

void APIRequestHelper::URLLoaderHandler::Abort(
    int error_code,
    const net::HttpResponseHeaders* headers,
    GURL url) {
  CHECK(result_callback_);
  APIRequestResult result =
      MakeAPIRequestResult(headers, error_code, std::move(url));
  // `headers` may be owned by the loader.
  url_loader_.reset();
  sse_parser_.RunAfterPendingEvents(
      base::BindOnce(std::move(result_callback_), std::move(result)));
}

void APIRequestHelper::URLLoaderHandler::OnParseErrorBody(
    ValueOrError result_value) {
  if (result_value.has_value() && result_value->is_dict()) {
    error_value_ = std::move(*result_value);
  }
  SendResult();
}

void APIRequestHelper::URLLoaderHandler::OnSSEValueReceived(
    ValueOrError result) {
  DCHECK(data_received_callback_);
  data_received_callback_.Run(std::move(result));
}

void APIRequestHelper::URLLoaderHandler::SendResult() {
  auto result = ToAPIRequestResult(std::move(url_loader_));
  result.value_body_ = std::move(error_value_);
  std::move(result_callback_).Run(std::move(result));
}

void APIRequestHelper::SetUrlLoaderFactoryForTesting(
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory) {
  url_loader_factory_ = std::move(url_loader_factory);
}

void ParseJsonNonBlocking(std::string json,
                          base::OnceCallback<void(ValueOrError)> callback) {
  auto task_runner = MakeDecoderTaskRunner();
  ParseJsonInWorkerTaskRunner(std::move(json), task_runner.get(),
                              std::move(callback));
}

}  // namespace api_request_helper
