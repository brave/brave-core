/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_API_REQUEST_HELPER_API_REQUEST_HELPER_H_
#define BRAVE_COMPONENTS_API_REQUEST_HELPER_API_REQUEST_HELPER_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/functional/callback_forward.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/scoped_refptr.h"
#include "base/time/time.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "brave/components/api_request_helper/sse_parser.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/cpp/simple_url_loader_stream_consumer.h"
#include "services/network/public/mojom/url_response_head.mojom-forward.h"
#include "url/gurl.h"

namespace net {
class HttpResponseHeaders;
struct RedirectInfo;
}  // namespace net

namespace network {
class SharedURLLoaderFactory;
}  // namespace network

namespace api_request_helper {

class APIRequestResult {
 public:
  APIRequestResult();
  APIRequestResult(int response_code,
                   base::Value value_body,
                   base::flat_map<std::string, std::string> headers,
                   int error_code,
                   GURL final_url);
  APIRequestResult(const APIRequestResult&) = delete;
  APIRequestResult& operator=(const APIRequestResult&) = delete;
  APIRequestResult(APIRequestResult&&);
  APIRequestResult& operator=(APIRequestResult&&);
  ~APIRequestResult();

  bool operator==(const APIRequestResult& other) const;

  bool Is2XXResponseCode() const;
  bool IsResponseCodeValid() const;

  // HTTP response code.
  int response_code() const { return response_code_; }

  // Extract the sanitized response as base::Value.
  base::Value TakeBody() &&;

  // Returns the sanitized response as base::Value.
  // Note: don't clone large responses, use TakeBody() instead.
  const base::Value& value_body() const { return value_body_; }

  // Serialize the sanitized response and returns it as string.
  // Note: use TakeBody()/value_body() instead where possible.
  std::string SerializeBodyToString() const;

  // HTTP response headers.
  const base::flat_map<std::string, std::string>& headers() const {
    return headers_;
  }
  // `net::Error` code
  int error_code() const { return error_code_; }
  // Actual url requested. May differ from original request url in case of
  // redirects happened. For a request aborted at a cross-origin redirect (see
  // `APIRequestOptions::same_origin_redirects_only`), the url it was
  // redirected to. Net also reports `net::ERR_UNSAFE_REDIRECT` for a redirect
  // to a scheme it won't follow, leaving this the url that redirected.
  GURL final_url() const { return final_url_; }

 private:
  friend class APIRequestHelper;

  int response_code_ = -1;
  base::Value value_body_;
  base::flat_map<std::string, std::string> headers_;
  int error_code_ = -1;
  GURL final_url_;
};

struct APIRequestOptions {
  bool auto_retry_on_network_change = false;
  bool enable_cache = false;
  // When exceeded, the request is aborted and the result has error code
  // `net::ERR_INSUFFICIENT_RESOURCES`. The result keeps the response's HTTP
  // status, so check `error_code()` and not only `Is2XXResponseCode()`. Unset
  // means `SimpleURLLoader::kMaxBoundedStringDownloadSize` for `RequestSSE()`,
  // and unbounded for `Request()`. To stream without a limit, use
  // `std::numeric_limits<size_t>::max()`.
  std::optional<size_t> max_body_size;
  std::optional<base::TimeDelta> timeout;
  // A redirect to another origin, which would also receive any
  // `Authorization` header, aborts with `net::ERR_UNSAFE_REDIRECT`.
  bool same_origin_redirects_only = false;
};

// What is known about a response once its headers arrive.
struct ResponseStartedInfo {
  ResponseStartedInfo();
  ResponseStartedInfo(const ResponseStartedInfo&);
  ResponseStartedInfo& operator=(const ResponseStartedInfo&);
  ResponseStartedInfo(ResponseStartedInfo&&) noexcept;
  ResponseStartedInfo& operator=(ResponseStartedInfo&&) noexcept;
  ~ResponseStartedInfo();

  GURL final_url;
  // -1 if unknown.
  int64_t content_length = -1;
  std::string mime_type;
  // Names are lowercase, as in `APIRequestResult::headers()`.
  base::flat_map<std::string, std::string> headers;
};

using ValueOrError = base::expected<base::Value, std::string>;

// Anyone is welcome to use APIRequestHelper to reduce boilerplate
// Unit tests which need to use the data decoding from this class can use
// data_decoder::test::InProcessDataDecoder to run all decode operations
// in-process.
class APIRequestHelper {
 public:
  using DataReceivedCallback =
      base::RepeatingCallback<void(ValueOrError result)>;
  using ResultCallback = base::OnceCallback<void(APIRequestResult)>;
  using ResponseStartedCallback =
      base::OnceCallback<void(const ResponseStartedInfo& info)>;
  using ResponseConversionCallback =
      base::OnceCallback<std::optional<std::string>(
          const std::string& raw_response)>;

  class URLLoaderHandler : public network::SimpleURLLoaderStreamConsumer {
   public:
    URLLoaderHandler(APIRequestHelper* api_request_helper,
                     scoped_refptr<base::SequencedTaskRunner> task_runner);
    ~URLLoaderHandler() override;
    URLLoaderHandler(const URLLoaderHandler&) = delete;
    URLLoaderHandler& operator=(const URLLoaderHandler&) = delete;

    void RegisterURLLoader(std::unique_ptr<network::SimpleURLLoader> loader);
    void SetResultCallback(ResultCallback result_callback);
    base::WeakPtr<URLLoaderHandler> GetWeakPtr();

    void send_sse_data_for_testing(std::string_view string_piece,
                                   bool is_sse,
                                   DataReceivedCallback callback);

   private:
    friend class APIRequestHelper;

    void ParseJsonImpl(std::string json,
                       base::OnceCallback<void(ValueOrError)> callback);

    // Runs the completion callback with the loader's result, which deletes
    // this handler. To stop without a result, call |APIRequestHelper::Cancel|.
    void SendResult();
    void OnSSEValueReceived(ValueOrError result);

    // network::SimpleURLLoaderStreamConsumer implementation:
    void OnDataReceived(std::string_view string_piece,
                        base::OnceClosure resume) override;
    void OnComplete(bool success) override;
    void OnRetry(base::OnceClosure start_retry) override;

    // This is used for one shot responses
    void OnResponse(ResponseConversionCallback conversion_callback,
                    std::optional<std::string> response_body);

    // Decode one shot responses
    void OnParseJsonResponse(APIRequestResult result,
                             ValueOrError result_value);

    void OnParseErrorBody(ValueOrError result_value);

    // If response is non-2xx, appends string_piece to error_body_buffer_.
    // Returns true if handled (caller should skip normal data dispatch).
    bool MaybeAppendToErrorBodyBuffer(std::string_view string_piece);

    // If response is non-2xx and error_body_buffer_ looks like JSON, kick off
    // async parse into error_value_. Returns true if handled (caller should
    // return).
    bool MaybeParseErrorBody();

    // Rejects a redirect to another origin.
    void OnRedirect(const GURL& url_before_redirect,
                    const net::RedirectInfo& redirect_info,
                    const network::mojom::URLResponseHead& response_head,
                    std::vector<std::string>* removed_headers);

    // Cancels the request, then sends a failed result once the events already
    // received are delivered.
    void Abort(int error_code,
               const net::HttpResponseHeaders* headers,
               GURL url);

    std::unique_ptr<network::SimpleURLLoader> url_loader_;
    raw_ptr<APIRequestHelper> api_request_helper_;

    DataReceivedCallback data_received_callback_;
    ResponseStartedCallback response_started_callback_;
    ResultCallback result_callback_;
    ResponseConversionCallback conversion_callback_;

    bool is_sse_ = false;
    std::optional<bool> is_response_fail_and_json_;
    base::Value error_value_;

    SSEParser sse_parser_;

    // Buffer for accumulating error response body chunks across OnDataReceived
    // calls. Parsed in OnComplete via MaybeParseErrorBody.
    std::string error_body_buffer_;

    // Limit on streamed body bytes, if any.
    std::optional<size_t> max_body_size_;
    size_t body_bytes_received_ = 0;

    // Captured at response start for results of requests aborted before
    // completion, since `url_loader_` only exposes them once finished.
    GURL final_url_;
    scoped_refptr<net::HttpResponseHeaders> response_headers_;

    const scoped_refptr<base::SequencedTaskRunner> task_runner_;

    base::WeakPtrFactory<URLLoaderHandler> weak_ptr_factory_{this};
  };

  using Ticket = uint32_t;
  using URLLoaderHandlerMap =
      base::flat_map<Ticket, std::unique_ptr<URLLoaderHandler>>;

  APIRequestHelper(
      net::NetworkTrafficAnnotationTag annotation_tag,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory);
  virtual ~APIRequestHelper();

  // Each response is expected in json format and will be validated through
  // JsonSanitizer. In cases where json contains values that are not supported
  // by the standard base/json parser it is necessary to convert such values
  // into string before validating the response. For these purposes
  // conversion_callback is added which receives raw response and can perform
  // necessary conversions.
  virtual Ticket Request(
      const std::string& method,
      const GURL& url,
      const std::string& payload,
      const std::string& payload_content_type,
      ResultCallback callback,
      const base::flat_map<std::string, std::string>& headers = {},
      const APIRequestOptions& request_options = {},
      ResponseConversionCallback conversion_callback = base::NullCallback());

  // TODO(petemill): Avoid needing this to be virtual only for mocking during
  // testing by using an interface, delegates, intercepting streaming, or
  // another pattern.
  virtual Ticket RequestSSE(
      const std::string& method,
      const GURL& url,
      const std::string& payload,
      const std::string& payload_content_type,
      DataReceivedCallback data_received_callback,
      ResultCallback result_callback,
      const base::flat_map<std::string, std::string>& headers,
      const APIRequestOptions& request_options);

  virtual Ticket RequestSSE(
      const std::string& method,
      const GURL& url,
      const std::string& payload,
      const std::string& payload_content_type,
      DataReceivedCallback data_received_callback,
      ResultCallback result_callback,
      const base::flat_map<std::string, std::string>& headers,
      const APIRequestOptions& request_options,
      ResponseStartedCallback response_started_callback);

  void Cancel(const Ticket& ticket);
  void CancelAll();

  bool HasPendingRequestsForTesting() const { return !url_loaders_.empty(); }

  void SetUrlLoaderFactoryForTesting(
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory);

 private:
  APIRequestHelper(const APIRequestHelper&) = delete;
  APIRequestHelper& operator=(const APIRequestHelper&) = delete;

  std::pair<Ticket, URLLoaderHandler*> CreateURLLoaderHandler(
      const std::string& method,
      const GURL& url,
      const std::string& payload,
      const std::string& payload_content_type,
      bool auto_retry_on_network_change,
      bool enable_cache,
      bool allow_http_error_result,
      const base::flat_map<std::string, std::string>& headers);

  // TODO(petemill): When Download has been removed, we don't need two versions
  // of CreateURLLoaderHandler
  std::pair<Ticket, URLLoaderHandler*> CreateRequestURLLoaderHandler(
      const std::string& method,
      const GURL& url,
      const std::string& payload,
      const std::string& payload_content_type,
      const APIRequestOptions& request_options,
      const base::flat_map<std::string, std::string>& headers,
      ResultCallback result_callback);

  void DeleteAndSendResult(Ticket ticket,
                           ResultCallback callback,
                           APIRequestResult result);

  net::NetworkTrafficAnnotationTag annotation_tag_;
  Ticket next_ticket_id_ = 0;
  URLLoaderHandlerMap url_loaders_;
  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  const scoped_refptr<base::SequencedTaskRunner> task_runner_;
  base::WeakPtrFactory<APIRequestHelper> weak_ptr_factory_{this};
};

void ParseJsonNonBlocking(std::string json,
                          base::OnceCallback<void(ValueOrError)> callback);

}  // namespace api_request_helper

#endif  // BRAVE_COMPONENTS_API_REQUEST_HELPER_API_REQUEST_HELPER_H_
