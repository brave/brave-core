// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ai_chat/core/browser/engine/oblivious_http_api_client.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "base/json/json_reader.h"
#include "base/memory/raw_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/test/values_test_util.h"
#include "base/values.h"
#include "brave/components/ai_chat/core/browser/ai_chat_credential_manager.h"
#include "brave/components/ai_chat/core/browser/engine/engine_consumer.h"
#include "brave/components/ai_chat/core/browser/engine/oai_message_utils.h"
#include "brave/components/ai_chat/core/browser/engine/oblivious_http_config_manager.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "components/prefs/testing_pref_service.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/http/http_status_code.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/mojom/oblivious_http_request.mojom.h"
#include "services/network/test/test_network_context.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

using ::testing::_;

namespace ai_chat {

namespace {

// Waits for JSON parses already posted to the thread pool, and their replies.
// Needed to assert that an event is not delivered, which no `RunUntil()`
// condition can wait for.
void WaitForPendingParses() {
  base::ThreadPoolInstance::Get()->FlushForTesting();
  base::test::TestFuture<void> replies_done;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, replies_done.GetCallback());
  EXPECT_TRUE(replies_done.Wait());
}

constexpr char kTestModelName[] = "test-model";
constexpr char kTestUpstreamModelName[] = "upstream-test-model";

// JSON body for a non-streaming OAI completion response.
constexpr char kNonStreamingResponseBody[] =
    R"({"choices":[{"message":{"content":"hello world"}}]})";

}  // namespace

class MockAIChatCredentialManager : public AIChatCredentialManager {
 public:
  using AIChatCredentialManager::AIChatCredentialManager;
  ~MockAIChatCredentialManager() override = default;

  MOCK_METHOD(void,
              FetchPremiumCredential,
              (base::OnceCallback<void(std::optional<CredentialCacheEntry>)>),
              (override));
  MOCK_METHOD(void, PutCredentialInCache, (CredentialCacheEntry), (override));
};

class MockObliviousHttpConfigManager : public ObliviousHttpConfigManager {
 public:
  explicit MockObliviousHttpConfigManager(PrefService* prefs)
      : ObliviousHttpConfigManager(/*url_loader_factory=*/nullptr, prefs) {}
  ~MockObliviousHttpConfigManager() override = default;

  MOCK_METHOD(void,
              RequestKeyConfig,
              (const std::string& model_name, KeyConfigCallback callback),
              (override));
};

class ObliviousHttpAPIClientUnitTest : public testing::Test,
                                       public network::TestNetworkContext {
 protected:
  void SetUp() override {
    prefs::RegisterProfilePrefs(prefs_.registry());
    prefs::RegisterLocalStatePrefs(prefs_.registry());

    credential_manager_ = std::make_unique<MockAIChatCredentialManager>(
        base::NullCallback(), &prefs_);
    ON_CALL(*credential_manager_, FetchPremiumCredential(_))
        .WillByDefault(
            [](base::OnceCallback<void(std::optional<CredentialCacheEntry>)>
                   cb) { std::move(cb).Run(std::nullopt); });

    client_ = std::make_unique<ObliviousHttpAPIClient>(
        /*url_loader_factory=*/nullptr,
        base::BindLambdaForTesting(
            [this]() -> network::mojom::NetworkContext* { return this; }),
        credential_manager_.get(), &prefs_);

    auto config_manager =
        std::make_unique<MockObliviousHttpConfigManager>(&prefs_);
    config_manager_ = config_manager.get();
    ON_CALL(*config_manager_, RequestKeyConfig(_, _))
        .WillByDefault([](const std::string&,
                          ObliviousHttpConfigManager::KeyConfigCallback cb) {
          std::move(cb).Run(ObliviousHttpConfigManager::KeyConfigResult{
              /*key_config=*/"test-key-config-bytes",
              /*endpoint_url=*/GURL("https://endpoint.test/inner"),
              /*upstream_model_name=*/kTestUpstreamModelName});
        });
    client_->SetConfigManagerForTesting(std::move(config_manager));
  }

  void TearDown() override { config_manager_ = nullptr; }

  void EmitRawChunk(const std::string& raw) {
    ASSERT_TRUE(chunk_client_.is_bound());
    chunk_client_->OnBodyChunk(raw);
    chunk_client_.FlushForTesting();
  }

  void EmitChunk(const std::string& content) {
    EmitRawChunk(absl::StrFormat(
        "data: {\"choices\":[{\"delta\":{\"content\":\"%s\"}}]}\n\n", content));
  }

  void CompleteWithInnerResponse(int response_code, std::string body) {
    ASSERT_TRUE(completion_client_.is_bound());
    auto inner = network::mojom::ObliviousHttpResponse::New();
    inner->response_code = response_code;
    inner->response_body = std::move(body);
    inner->headers =
        net::HttpResponseHeaders::TryToCreate("HTTP/1.1 200 OK\r\n");
    completion_client_->OnCompleted(
        network::mojom::ObliviousHttpCompletionResult::NewInnerResponse(
            std::move(inner)));
    completion_client_.FlushForTesting();
  }

  void PerformRequest(bool enable_data_received_callback = false) {
    auto leo = mojom::LeoModelOptions::New();
    leo->name = kTestModelName;
    auto model_options =
        mojom::ModelOptions::NewLeoModelOptions(std::move(leo));

    OAIMessage msg;
    msg.role = "user";
    msg.content.push_back(mojom::ContentBlock::NewTextContentBlock(
        mojom::TextContentBlock::New("Hello")));

    EngineConsumer::GenerationDataCallback data_received_callback;
    if (enable_data_received_callback) {
      data_received_callback = base::BindLambdaForTesting(
          [&](EngineConsumer::GenerationResultData data) {
            received_chunks_.push_back(std::move(data));
            if (on_chunk_received_) {
              on_chunk_received_.Run();
            }
          });
    }

    std::vector<OAIMessage> messages;
    messages.push_back(std::move(msg));
    client_->PerformRequest(*model_options, std::move(messages), std::nullopt,
                            std::move(data_received_callback),
                            future_.GetCallback());
  }

  // network::TestNetworkContext:
  void GetViaObliviousHttp(
      network::mojom::ObliviousHttpRequestPtr request,
      mojo::PendingRemote<network::mojom::ObliviousHttpClient> client)
      override {
    last_request_ = std::move(request);
    EXPECT_NE(std::string::npos, last_request_->relay_url.spec().find(
                                     "v1/models/test-model/relay"));
    completion_client_.Bind(std::move(client));

    if (last_request_->enable_chunking &&
        last_request_->chunk_client.is_valid()) {
      chunk_client_.Bind(std::move(last_request_->chunk_client));
    }
  }

  base::test::TaskEnvironment task_environment_;
  TestingPrefServiceSimple prefs_;
  std::unique_ptr<MockAIChatCredentialManager> credential_manager_;
  std::unique_ptr<ObliviousHttpAPIClient> client_;
  raw_ptr<MockObliviousHttpConfigManager> config_manager_ = nullptr;
  base::test::TestFuture<EngineConsumer::GenerationResult> future_;
  std::vector<EngineConsumer::GenerationResultData> received_chunks_;
  base::RepeatingClosure on_chunk_received_;
  network::mojom::ObliviousHttpRequestPtr last_request_;
  mojo::Remote<network::mojom::ObliviousHttpClient> completion_client_;
  mojo::Remote<network::mojom::ObliviousHttpChunkClient> chunk_client_;
};

TEST_F(ObliviousHttpAPIClientUnitTest, PerformRequest_NonStreaming_Completes) {
  PerformRequest();

  ASSERT_FALSE(last_request_.is_null());
  EXPECT_FALSE(last_request_->enable_chunking);
  EXPECT_FALSE(last_request_->chunk_client.is_valid());

  CompleteWithInnerResponse(net::HTTP_OK, kNonStreamingResponseBody);
  auto result = future_.Take();

  ASSERT_TRUE(result.has_value());
  ASSERT_TRUE(result->event->is_completion_event());
  EXPECT_EQ("hello world", result->event->get_completion_event()->completion);
}

TEST_F(ObliviousHttpAPIClientUnitTest,
       PerformRequest_Streaming_DeliversChunksAndCompletion) {
  PerformRequest(/*enable_data_received_callback=*/true);

  ASSERT_FALSE(last_request_.is_null());
  EXPECT_TRUE(last_request_->enable_chunking);

  EmitChunk("part1");
  EmitChunk("part2");

  CompleteWithInnerResponse(net::HTTP_OK, "");
  auto result = future_.Take();

  ASSERT_EQ(2u, received_chunks_.size());
  ASSERT_TRUE(received_chunks_[0].event->is_completion_event());
  EXPECT_EQ("part1",
            received_chunks_[0].event->get_completion_event()->completion);
  ASSERT_TRUE(received_chunks_[1].event->is_completion_event());
  EXPECT_EQ("part2",
            received_chunks_[1].event->get_completion_event()->completion);

  ASSERT_TRUE(result.has_value());
  ASSERT_TRUE(result->event->is_completion_event());
  EXPECT_EQ("", result->event->get_completion_event()->completion);
}

// Events are parsed on a worker sequence, so a request can complete while
// several of its events are still being parsed. The completion follows them.
TEST_F(ObliviousHttpAPIClientUnitTest,
       PerformRequest_Streaming_CompletesAfterPendingEvents) {
  PerformRequest(/*enable_data_received_callback=*/true);
  {
    // Holds the parses until the request has completed.
    base::test::TaskEnvironment::ParallelExecutionFence fence;
    EmitChunk("part1");
    EmitChunk("part2");
    CompleteWithInnerResponse(net::HTTP_OK, "");
    EXPECT_TRUE(received_chunks_.empty());
    EXPECT_FALSE(future_.IsReady());
  }
  auto result = future_.Take();

  ASSERT_EQ(2u, received_chunks_.size());
  ASSERT_TRUE(received_chunks_[0].event->is_completion_event());
  EXPECT_EQ("part1",
            received_chunks_[0].event->get_completion_event()->completion);
  ASSERT_TRUE(received_chunks_[1].event->is_completion_event());
  EXPECT_EQ("part2",
            received_chunks_[1].event->get_completion_event()->completion);
  ASSERT_TRUE(result.has_value());
}

// Nothing is delivered after a data callback clears all queries. Using the
// deleted `InnerClient` after the callback is only reported under ASan.
TEST_F(ObliviousHttpAPIClientUnitTest,
       PerformRequest_Streaming_ClearAllQueriesFromDataCallback) {
  on_chunk_received_ =
      base::BindLambdaForTesting([&]() { client_->ClearAllQueries(); });
  PerformRequest(/*enable_data_received_callback=*/true);

  EmitChunk("part1");
  EmitChunk("part2");
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return !received_chunks_.empty(); }));
  // So that a second delivery would be seen.
  WaitForPendingParses();
  EXPECT_EQ(1u, received_chunks_.size());
}

TEST_F(ObliviousHttpAPIClientUnitTest,
       PerformRequest_Streaming_SkipsMalformedChunks) {
  PerformRequest(/*enable_data_received_callback=*/true);

  ASSERT_FALSE(last_request_.is_null());
  EXPECT_TRUE(last_request_->enable_chunking);

  EmitChunk("good1");
  EmitRawChunk("this is not valid json or sse\n");
  EmitChunk("good2");
  EmitRawChunk("{\"also\": \"garbage\"}\n");
  EmitChunk("good3");

  CompleteWithInnerResponse(net::HTTP_OK, "");
  ASSERT_TRUE(future_.Wait());

  ASSERT_EQ(3u, received_chunks_.size());
  ASSERT_TRUE(received_chunks_[0].event->is_completion_event());
  EXPECT_EQ("good1",
            received_chunks_[0].event->get_completion_event()->completion);
  ASSERT_TRUE(received_chunks_[1].event->is_completion_event());
  EXPECT_EQ("good2",
            received_chunks_[1].event->get_completion_event()->completion);
  ASSERT_TRUE(received_chunks_[2].event->is_completion_event());
  EXPECT_EQ("good3",
            received_chunks_[2].event->get_completion_event()->completion);
}

TEST_F(ObliviousHttpAPIClientUnitTest,
       PerformRequest_NonStreaming_BadStatusCode) {
  PerformRequest();

  CompleteWithInnerResponse(net::HTTP_INTERNAL_SERVER_ERROR, "");
  auto result = future_.Take();

  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(mojom::APIError::ConnectionIssue, result.error());
  ASSERT_TRUE(result.error().details);
  // The outer response code is OK, so status_code reflects that while the bad
  // inner response code is surfaced via inner_status_code.
  EXPECT_EQ(net::HTTP_OK, result.error().details->status_code);
  EXPECT_EQ(net::HTTP_INTERNAL_SERVER_ERROR,
            result.error().details->inner_status_code);
}

TEST_F(ObliviousHttpAPIClientUnitTest, PerformRequest_Streaming_BadStatusCode) {
  PerformRequest(/*enable_data_received_callback=*/true);

  ASSERT_FALSE(last_request_.is_null());
  EXPECT_TRUE(last_request_->enable_chunking);

  EmitChunk("part1");
  EmitChunk("part2");

  CompleteWithInnerResponse(net::HTTP_INTERNAL_SERVER_ERROR, "");
  auto result = future_.Take();

  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(mojom::APIError::ConnectionIssue, result.error());
  ASSERT_TRUE(result.error().details);
  EXPECT_EQ(net::HTTP_OK, result.error().details->status_code);
  EXPECT_EQ(net::HTTP_INTERNAL_SERVER_ERROR,
            result.error().details->inner_status_code);
}

TEST_F(ObliviousHttpAPIClientUnitTest,
       PerformRequest_InnerUnauthorized_ReturnsConnectionIssue) {
  PerformRequest();
  CompleteWithInnerResponse(net::HTTP_UNAUTHORIZED, "");
  auto result = future_.Take();
  ASSERT_FALSE(result.has_value());
  // An inner 401 is mapped to InvalidAPIKey but overridden to ConnectionIssue
  // to avoid showing the BYOM API key error in the UI.
  EXPECT_EQ(mojom::APIError::ConnectionIssue, result.error());
  ASSERT_TRUE(result.error().details);
  EXPECT_EQ(net::HTTP_OK, result.error().details->status_code);
  EXPECT_EQ(net::HTTP_UNAUTHORIZED, result.error().details->inner_status_code);
}

TEST_F(ObliviousHttpAPIClientUnitTest,
       PerformRequest_InnerPaymentRequired_ReturnsConnectionIssue) {
  PerformRequest();
  CompleteWithInnerResponse(net::HTTP_PAYMENT_REQUIRED, "");
  auto result = future_.Take();
  ASSERT_FALSE(result.has_value());
  // The user doesn't pay the provider for these models, so the BYOM payment
  // error must not be shown.
  EXPECT_EQ(mojom::APIError::ConnectionIssue, result.error());
  ASSERT_TRUE(result.error().details);
  EXPECT_EQ(net::HTTP_PAYMENT_REQUIRED,
            result.error().details->inner_status_code);
}

TEST_F(ObliviousHttpAPIClientUnitTest,
       PerformRequest_Streaming_ToolCallAndNearAIResult) {
  PerformRequest(/*enable_data_received_callback=*/true);

  ASSERT_FALSE(last_request_.is_null());
  EXPECT_TRUE(last_request_->enable_chunking);

  // Emit a web_context_search tool call request.
  EmitRawChunk(
      "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{"
      "\"id\":\"call_abc\","
      "\"function\":{\"name\":\"web_context_search\","
      "\"arguments\":\"{\\\"query\\\":\\\"brave browser\\\"}\"}"
      "}]}}]}\n\n");

  // Emit a nearai server tool result for the same tool call.
  EmitRawChunk(
      "data: {\"choices\":[{\"delta\":{\"nearai_tool_result\":{"
      "\"tool_call_id\":\"call_abc\","
      "\"output\":\"Brave is a privacy-focused browser.\""
      "}}}]}\n\n");

  CompleteWithInnerResponse(net::HTTP_OK, "");
  ASSERT_TRUE(future_.Wait());

  ASSERT_EQ(2u, received_chunks_.size());

  // First event: tool call request.
  ASSERT_TRUE(received_chunks_[0].event->is_tool_use_event());
  const auto& tool_call = received_chunks_[0].event->get_tool_use_event();
  EXPECT_EQ("web_context_search", tool_call->tool_name);
  EXPECT_EQ("call_abc", tool_call->id);
  EXPECT_EQ("{\"query\":\"brave browser\"}", tool_call->arguments_json);
  EXPECT_FALSE(tool_call->is_server_result);
  ASSERT_TRUE(received_chunks_[0].model_key.has_value());
  EXPECT_EQ("chat-test-model", *received_chunks_[0].model_key);

  // Second event: nearai server tool result.
  ASSERT_TRUE(received_chunks_[1].event->is_tool_use_event());
  const auto& tool_result = received_chunks_[1].event->get_tool_use_event();
  EXPECT_EQ("call_abc", tool_result->id);
  EXPECT_TRUE(tool_result->is_server_result);
  ASSERT_TRUE(tool_result->output.has_value());
  ASSERT_EQ(1u, tool_result->output->size());
  ASSERT_TRUE((*tool_result->output)[0]->is_text_content_block());
  EXPECT_EQ("Brave is a privacy-focused browser.",
            (*tool_result->output)[0]->get_text_content_block()->text);
  ASSERT_TRUE(received_chunks_[1].model_key.has_value());
  EXPECT_EQ("chat-test-model", *received_chunks_[1].model_key);
}

TEST_F(ObliviousHttpAPIClientUnitTest, PerformRequest_BadOuterResponseCode) {
  const struct {
    int response_code;
    mojom::APIError expected_error;
  } kCases[] = {
      {net::HTTP_INTERNAL_SERVER_ERROR, mojom::APIError::ConnectionIssue},
      {net::HTTP_UNAUTHORIZED, mojom::APIError::ConnectionIssue},
      {net::HTTP_PAYMENT_REQUIRED, mojom::APIError::ConnectionIssue},
      {net::HTTP_TOO_MANY_REQUESTS, mojom::APIError::RateLimitReached},
  };

  for (const auto& c : kCases) {
    completion_client_.reset();

    PerformRequest();

    ASSERT_TRUE(completion_client_.is_bound());
    completion_client_->OnCompleted(
        network::mojom::ObliviousHttpCompletionResult::
            NewOuterResponseErrorCode(c.response_code));
    completion_client_.FlushForTesting();
    auto result = future_.Take();

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(c.expected_error, result.error());
    ASSERT_TRUE(result.error().details);
    // For outer errors there is no inner response, so inner_status_code is 0.
    EXPECT_EQ(c.response_code, result.error().details->status_code);
    EXPECT_EQ(0, result.error().details->inner_status_code);
  }
}

TEST_F(ObliviousHttpAPIClientUnitTest, PerformRequest_UsesUpstreamModelName) {
  PerformRequest();

  ASSERT_FALSE(last_request_.is_null());
  ASSERT_TRUE(last_request_->request_body);

  EXPECT_THAT(base::test::ParseJsonDict(last_request_->request_body->content,
                                        base::JSON_PARSE_RFC),
              base::test::DictionaryHasValue(
                  "model", base::Value(kTestUpstreamModelName)));
}

TEST_F(ObliviousHttpAPIClientUnitTest,
       PerformRequest_Success_DoesNotPutCredentialInCache) {
  ON_CALL(*credential_manager_, FetchPremiumCredential(_))
      .WillByDefault(
          [&](base::OnceCallback<void(std::optional<CredentialCacheEntry>)>
                  cb) {
            std::move(cb).Run(CredentialCacheEntry{
                "valid-token", base::Time::Now() + base::Hours(1)});
          });

  EXPECT_CALL(*credential_manager_, PutCredentialInCache(_)).Times(0);

  PerformRequest();
  CompleteWithInnerResponse(net::HTTP_OK, kNonStreamingResponseBody);
  auto result = future_.Take();

  ASSERT_TRUE(result.has_value());
}

TEST_F(ObliviousHttpAPIClientUnitTest,
       PerformRequest_OuterUnauthorized_DoesNotPutCredentialInCache) {
  ON_CALL(*credential_manager_, FetchPremiumCredential(_))
      .WillByDefault(
          [&](base::OnceCallback<void(std::optional<CredentialCacheEntry>)>
                  cb) {
            std::move(cb).Run(CredentialCacheEntry{
                "invalid-token", base::Time::Now() + base::Hours(1)});
          });

  EXPECT_CALL(*credential_manager_, PutCredentialInCache(_)).Times(0);

  PerformRequest();
  completion_client_->OnCompleted(
      network::mojom::ObliviousHttpCompletionResult::NewOuterResponseErrorCode(
          net::HTTP_UNAUTHORIZED));
  completion_client_.FlushForTesting();
  auto result = future_.Take();

  ASSERT_FALSE(result.has_value());
}

TEST_F(ObliviousHttpAPIClientUnitTest,
       PerformRequest_FailedKeyConfigFetch_PutsCredentialInCache) {
  ON_CALL(*credential_manager_, FetchPremiumCredential(_))
      .WillByDefault(
          [&](base::OnceCallback<void(std::optional<CredentialCacheEntry>)>
                  cb) {
            std::move(cb).Run(CredentialCacheEntry{
                "valid-token", base::Time::Now() + base::Hours(1)});
          });

  EXPECT_CALL(*config_manager_, RequestKeyConfig(_, _))
      .WillOnce([](const std::string&,
                   ObliviousHttpConfigManager::KeyConfigCallback cb) {
        std::move(cb).Run(std::nullopt);
      });

  EXPECT_CALL(*credential_manager_, PutCredentialInCache(_)).Times(1);

  PerformRequest();
  auto result = future_.Take();

  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(mojom::APIError::ConnectionIssue, result.error());
}

}  // namespace ai_chat
