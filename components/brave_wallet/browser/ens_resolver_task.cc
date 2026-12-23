/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/ens_resolver_task.h"

#include <optional>
#include <utility>

#include "base/check.h"
#include "base/check_op.h"
#include "base/json/json_writer.h"
#include "base/no_destructor.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "brave/components/api_request_helper/api_request_helper.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/eth_data_builder.h"
#include "brave/components/brave_wallet/browser/eth_requests.h"
#include "brave/components/brave_wallet/browser/eth_response_parser.h"
#include "brave/components/brave_wallet/browser/json_rpc_requests_helper.h"
#include "brave/components/brave_wallet/browser/json_rpc_response_parser.h"
#include "brave/components/brave_wallet/common/eth_abi_utils.h"
#include "brave/components/brave_wallet/common/hash_utils.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "components/grit/brave_components_strings.h"
#include "net/base/net_errors.h"
#include "third_party/abseil-cpp/absl/cleanup/cleanup.h"

namespace brave_wallet {
namespace {

constexpr char kErrorDataPath[] = "error.data";
constexpr int kMaxOffchainUrlAttempts = 4;

bool Is4XXResponseCode(int response_code) {
  return response_code >= 400 && response_code < 500;
}

std::optional<std::vector<uint8_t>> ExtractGatewayResult(
    const base::Value& json_value) {
  if (!json_value.is_dict()) {
    return std::nullopt;
  }
  auto* data = json_value.GetDict().FindString("data");
  if (!data) {
    return std::nullopt;
  }

  std::vector<uint8_t> result;
  if (!PrefixedHexStringToBytes(*data, &result)) {
    return std::nullopt;
  }
  return result;
}

EnsResolverTaskError MakeInternalError() {
  return EnsResolverTaskError(
      mojom::ProviderError::kInternalError,
      l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
}

EnsResolverTaskError ParseErrorResult(const base::Value& json_value) {
  // Contract reverts like `ResolverNotFound(bytes)` mean the name can't be
  // resolved.
  if (json_value.is_dict() &&
      json_value.GetDict().FindStringByDottedPath(kErrorDataPath)) {
    return MakeInternalError();
  }

  EnsResolverTaskError task_error;
  brave_wallet::ParseErrorResult<mojom::ProviderError>(
      json_value, &task_error.error, &task_error.error_message);

  return task_error;
}

EthAddress GetUniversalResolverAddress() {
  return *EthAddress::From0xHex(kEnsUniversalResolverAddress);
}

}  // namespace

EnsResolverTaskResult::EnsResolverTaskResult() = default;
EnsResolverTaskResult::EnsResolverTaskResult(
    std::vector<uint8_t> resolved_result,
    bool need_to_allow_offchain)
    : resolved_result(std::move(resolved_result)),
      need_to_allow_offchain(need_to_allow_offchain) {}
EnsResolverTaskResult::EnsResolverTaskResult(const EnsResolverTaskResult&) =
    default;
EnsResolverTaskResult::EnsResolverTaskResult(EnsResolverTaskResult&&) = default;
EnsResolverTaskResult& EnsResolverTaskResult::operator=(
    const EnsResolverTaskResult&) = default;
EnsResolverTaskResult& EnsResolverTaskResult::operator=(
    EnsResolverTaskResult&&) = default;
EnsResolverTaskResult::~EnsResolverTaskResult() = default;

EnsResolverTaskError::EnsResolverTaskError() = default;
EnsResolverTaskError::EnsResolverTaskError(mojom::ProviderError error,
                                           std::string error_message)
    : error(error), error_message(error_message) {}
EnsResolverTaskError::EnsResolverTaskError(const EnsResolverTaskError&) =
    default;
EnsResolverTaskError::EnsResolverTaskError(EnsResolverTaskError&&) = default;
EnsResolverTaskError& EnsResolverTaskError::operator=(
    const EnsResolverTaskError&) = default;
EnsResolverTaskError& EnsResolverTaskError::operator=(EnsResolverTaskError&&) =
    default;
EnsResolverTaskError::~EnsResolverTaskError() = default;

std::vector<uint8_t> MakeAddrCall(const std::string& domain) {
  return eth_abi::TupleEncoder()
      .AddFixedBytes(Namehash(domain))
      .EncodeWithSelector(kAddrBytes32Selector);
}

std::vector<uint8_t> MakeAddrCall(const std::string& domain,
                                  uint32_t coin_type) {
  return eth_abi::TupleEncoder()
      .AddFixedBytes(Namehash(domain))
      .AddUint256(coin_type)
      .EncodeWithSelector(kAddrBytes32Uint256Selector);
}

std::vector<uint8_t> MakeContentHashCall(const std::string& domain) {
  return eth_abi::TupleEncoder()
      .AddFixedBytes(Namehash(domain))
      .EncodeWithSelector(kContentHashBytes32Selector);
}

OffchainLookupData::OffchainLookupData() = default;
OffchainLookupData::OffchainLookupData(const OffchainLookupData&) = default;
OffchainLookupData::OffchainLookupData(OffchainLookupData&&) = default;
OffchainLookupData& OffchainLookupData::operator=(const OffchainLookupData&) =
    default;
OffchainLookupData& OffchainLookupData::operator=(OffchainLookupData&&) =
    default;
OffchainLookupData::~OffchainLookupData() = default;

std::optional<OffchainLookupData> OffchainLookupData::ExtractFromJson(
    const base::Value& json_value) {
  if (!json_value.is_dict()) {
    return std::nullopt;
  }

  auto* error_data =
      json_value.GetDict().FindStringByDottedPath(kErrorDataPath);
  if (!error_data) {
    return std::nullopt;
  }

  auto bytes = PrefixedHexStringToBytes(*error_data);
  if (!bytes) {
    return std::nullopt;
  }

  return ExtractFromEthAbiPayload(*bytes);
}

std::optional<OffchainLookupData> OffchainLookupData::ExtractFromEthAbiPayload(
    eth_abi::Span bytes) {
  auto selector_and_args =
      eth_abi::ExtractFunctionSelectorAndArgsFromCall(bytes);
  if (!selector_and_args) {
    return std::nullopt;
  }
  auto [selector, args] = *selector_and_args;

  // error OffchainLookup(address sender, string[] urls, bytes callData,
  // bytes4 callbackFunction, bytes extraData)
  if (selector != kOffchainLookupSelector) {
    return std::nullopt;
  }
  auto sender = eth_abi::ExtractAddressFromTuple(args, 0);
  auto urls = eth_abi::ExtractStringArrayFromTuple(args, 1);
  auto call_data = eth_abi::ExtractBytesFromTuple(args, 2);
  auto callback_function = eth_abi::ExtractFixedBytesFromTuple<4>(args, 3);
  auto extra_data = eth_abi::ExtractBytesFromTuple(args, 4);

  if (!sender || !urls || !call_data || !callback_function || !extra_data) {
    return std::nullopt;
  }

  OffchainLookupData result;
  result.sender = *sender;
  result.urls = urls.value();
  result.call_data = call_data.value();
  result.callback_function = callback_function.value();
  result.extra_data = extra_data.value();
  return result;
}

EnsResolverTask::EnsResolverTask(
    DoneCallback done_callback,
    APIRequestHelper* api_request_helper,
    APIRequestHelper* api_request_helper_ens_offchain,
    std::vector<uint8_t> ens_call,
    const std::string& domain,
    const GURL& network_url,
    std::optional<bool> allow_offchain)
    : done_callback_(std::move(done_callback)),
      api_request_helper_(api_request_helper),
      api_request_helper_ens_offchain_(api_request_helper_ens_offchain),
      ens_call_(std::move(ens_call)),
      domain_(domain),
      network_url_(network_url),
      allow_offchain_(allow_offchain) {
  DCHECK(api_request_helper_);
  DCHECK(api_request_helper_ens_offchain_);
}

EnsResolverTask::~EnsResolverTask() = default;

// static
base::RepeatingCallback<void(EnsResolverTask* task)>&
EnsResolverTask::GetWorkOnTaskForTesting() {
  static base::NoDestructor<
      base::RepeatingCallback<void(EnsResolverTask * task)>>
      callback;
  return *callback.get();
}

void EnsResolverTask::SetResultForTesting(
    std::optional<EnsResolverTaskResult> task_result,
    std::optional<EnsResolverTaskError> task_error) {
  task_result_ = std::move(task_result);
  task_error_ = std::move(task_error);
}

void EnsResolverTask::ScheduleWorkOnTask() {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&EnsResolverTask::WorkOnTask,
                                weak_ptr_factory_.GetWeakPtr()));
}

void EnsResolverTask::WorkOnTask() {
  if (!GetWorkOnTaskForTesting().is_null()) {
    GetWorkOnTaskForTesting().Run(this);
  }

  if (task_result_) {
    std::move(done_callback_).Run(this, std::move(task_result_), std::nullopt);
    // `this` is not valid here
    return;
  }
  if (task_error_) {
    std::move(done_callback_).Run(this, std::nullopt, std::move(task_error_));
    // `this` is not valid here.
    return;
  }

  if (offchain_lookup_data_) {
    FetchOffchainData();
    return;
  }

  if (offchain_callback_call_) {
    FetchOffchainCallback();
    return;
  }

  // Results with either
  // - `task_result_` filled with abi-encoded requested record and done, or
  // - `task_error_` filled with error and done, or
  // - non-empty `offchain_lookup_data_` to start offchain lookup iterations.
  FetchWithUniversalResolver();
}

void EnsResolverTask::FetchWithUniversalResolver() {
  DCHECK(!task_result_);

  auto dns_encoded_name = ens::DnsEncode(domain_);
  if (!dns_encoded_name) {
    task_error_.emplace(MakeInternalError());
    ScheduleWorkOnTask();
    return;
  }

  // https://docs.ens.domains/resolvers/universal/#forward-resolution
  auto resolve_call = eth_abi::TupleEncoder()
                          .AddBytes(*dns_encoded_name)
                          .AddBytes(ens_call_)
                          .EncodeWithSelector(kResolveBytesBytesSelector);
  CallUniversalResolver(resolve_call);
}

void EnsResolverTask::FetchOffchainData() {
  DCHECK(offchain_lookup_data_);

  GURL offchain_url;
  bool data_substituted = false;
  bool valid_sender = true;

  if (!allow_offchain_.has_value()) {
    // No explicit offchain lookup decision. Will popup ui.
    task_result_.emplace();
    task_result_->need_to_allow_offchain = true;
    ScheduleWorkOnTask();
    return;
  } else if (!allow_offchain_.value()) {
    // Offchain lookup explicitly disabled.
    task_error_.emplace(MakeInternalError());
    ScheduleWorkOnTask();
    return;
  }

  if (offchain_lookup_attemps_left_ <= 0) {
    // No more attempts left results in a error.
    task_error_.emplace(MakeInternalError());
    ScheduleWorkOnTask();
    return;
  }

  if (!offchain_lookup_data_->sender) {
    task_error_.emplace(MakeInternalError());
    ScheduleWorkOnTask();
    return;
  }

  // Sender must match called contract per
  // https://eips.ethereum.org/EIPS/eip-3668#client-lookup-protocol #5.
  if (*(offchain_lookup_data_->sender) != GetUniversalResolverAddress()) {
    valid_sender = false;
  }

  // Pick next valid HTTPS url per
  // https://eips.ethereum.org/EIPS/eip-3668#client-lookup-protocol #6-9.
  while (offchain_url_attempts_left_ > 0 &&
         offchain_url_index_ < offchain_lookup_data_->urls.size()) {
    std::string url_string = offchain_lookup_data_->urls[offchain_url_index_++];
    base::ReplaceSubstringsAfterOffset(&url_string, 0, "{sender}",
                                       offchain_lookup_data_->sender->ToHex());
    const bool has_data_placeholder = url_string.contains("{data}");
    base::ReplaceSubstringsAfterOffset(&url_string, 0, "{data}",
                                       ToHex(offchain_lookup_data_->call_data));
    GURL url(url_string);
    if (url.is_valid() && url.SchemeIsHTTPOrHTTPS() &&
        url.SchemeIsCryptographic()) {
      offchain_url = std::move(url);
      data_substituted = has_data_placeholder;
      break;
    }
  }

  if (!valid_sender || !offchain_url.is_valid()) {
    task_error_.emplace(MakeInternalError());
    ScheduleWorkOnTask();
    return;
  }

  offchain_url_attempts_left_--;
  DCHECK_GE(offchain_url_attempts_left_, 0);

  std::string payload;
  if (!data_substituted) {
    base::DictValue payload_dict;
    payload_dict.Set("sender", offchain_lookup_data_->sender->ToHex());
    payload_dict.Set("data", ToHex(offchain_lookup_data_->call_data));
    base::JSONWriter::Write(payload_dict, &payload);
  }

  api_request_helper_ens_offchain_->Request(
      payload.empty() ? "GET" : "POST", offchain_url, payload,
      "application/json",
      base::BindOnce(&EnsResolverTask::OnFetchOffchainDone,
                     weak_ptr_factory_.GetWeakPtr()));
}

void EnsResolverTask::OnFetchOffchainDone(APIRequestResult api_request_result) {
  absl::Cleanup cleanup([this] { this->WorkOnTask(); });

  // A download that fails after the headers arrive keeps its 2xx status, so
  // check the network error too.
  if (api_request_result.error_code() != net::OK ||
      !api_request_result.Is2XXResponseCode()) {
    // Per EIP-3668 #8, 4xx responses must stop immediately without trying
    // fallback URLs. For 5xx or transport errors (step #9), fall back to the
    // next URL if any attempts remain.
    const bool has_fallback =
        !Is4XXResponseCode(api_request_result.response_code()) &&
        offchain_lookup_data_ && offchain_url_attempts_left_ > 0 &&
        offchain_url_index_ < offchain_lookup_data_->urls.size();
    if (has_fallback) {
      return;
    }
    task_error_.emplace(MakeInternalError());
    return;
  }

  auto bytes_result = ExtractGatewayResult(api_request_result.value_body());
  if (!bytes_result) {
    task_error_.emplace(MakeInternalError());
    return;
  }

  offchain_lookup_attemps_left_--;
  DCHECK_GE(offchain_lookup_attemps_left_, 0);

  offchain_callback_call_ =
      eth_abi::TupleEncoder()
          .AddBytes(*bytes_result)
          .AddBytes(offchain_lookup_data_->extra_data)
          .EncodeWithSelector(offchain_lookup_data_->callback_function);

  offchain_lookup_data_.reset();
  offchain_url_index_ = 0;
  offchain_url_attempts_left_ = 0;
}

void EnsResolverTask::FetchOffchainCallback() {
  DCHECK(!offchain_lookup_data_);
  DCHECK(offchain_callback_call_);
  DCHECK(!task_result_);

  auto callback_call = std::move(*offchain_callback_call_);
  offchain_callback_call_.reset();
  CallUniversalResolver(callback_call);
}

void EnsResolverTask::CallUniversalResolver(eth_abi::Span call) {
  RequestInternal(
      eth::GetCallPayload(GetUniversalResolverAddress().ToHex(), ToHex(call)),
      base::BindOnce(&EnsResolverTask::OnCallUniversalResolverDone,
                     weak_ptr_factory_.GetWeakPtr()));
}

void EnsResolverTask::OnCallUniversalResolverDone(
    APIRequestResult api_request_result) {
  absl::Cleanup cleanup([this] { this->WorkOnTask(); });

  if (!api_request_result.Is2XXResponseCode()) {
    task_error_.emplace(MakeInternalError());
    return;
  }

  if (auto offchain_lookup = OffchainLookupData::ExtractFromJson(
          api_request_result.value_body())) {
    offchain_lookup_data_ = std::move(offchain_lookup);
    offchain_url_index_ = 0;
    offchain_url_attempts_left_ = kMaxOffchainUrlAttempts;
    return;
  }

  auto bytes_result = ParseDecodedBytesResult(api_request_result.value_body());
  if (!bytes_result) {
    task_error_ = ParseErrorResult(api_request_result.value_body());
    return;
  }

  // Both `resolve` and its offchain callback return
  // `(bytes result, address resolver)`.
  auto resolved_result = eth_abi::ExtractBytesFromTuple(*bytes_result, 0);
  if (!resolved_result) {
    task_error_.emplace(MakeInternalError());
    return;
  }

  task_result_.emplace();
  task_result_->resolved_result = std::move(*resolved_result);
}

void EnsResolverTask::RequestInternal(const std::string& json_payload,
                                      RequestIntermediateCallback callback) {
  api_request_helper_->Request(
      "POST", network_url_, json_payload, "application/json",
      std::move(callback),
      MakeCommonJsonRpcHeaders(json_payload, network_url_));
}

}  // namespace brave_wallet
