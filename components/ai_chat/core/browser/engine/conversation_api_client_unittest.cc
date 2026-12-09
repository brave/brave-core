/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ai_chat/core/browser/engine/conversation_api_client.h"

#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/test/values_test_util.h"
#include "base/values.h"
#include "brave/components/ai_chat/core/browser/ai_chat_credential_manager.h"
#include "brave/components/ai_chat/core/browser/constants.h"
#include "brave/components/ai_chat/core/browser/engine/engine_consumer.h"
#include "brave/components/ai_chat/core/browser/engine/oai_message_utils.h"
#include "brave/components/ai_chat/core/browser/engine/test_utils.h"
#include "brave/components/ai_chat/core/browser/model_service.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "brave/components/ai_chat/core/common/test_utils.h"
#include "brave/components/api_request_helper/api_request_helper.h"
#include "brave/components/api_request_helper/mock_api_request_helper.h"
#include "brave/components/l10n/common/test/scoped_default_locale.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/browser/test_utils.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "net/base/net_errors.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_status_code.h"
#include "net/traffic_annotation/network_traffic_annotation_test_helper.h"
#include "services/network/public/cpp/network_context_getter.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"

using ::testing::_;
using ::testing::Sequence;
using DataReceivedCallback =
    api_request_helper::APIRequestHelper::DataReceivedCallback;
using ResultCallback = api_request_helper::APIRequestHelper::ResultCallback;
using Ticket = api_request_helper::APIRequestHelper::Ticket;
using api_request_helper::MockAPIRequestHelper;

namespace ai_chat {

namespace {

constexpr char kTestContent[] = "test content";

struct ContentBlockTestParam {
  std::string name;
  base::RepeatingCallback<mojom::ContentBlockPtr()> get_test_content_block;
  std::string expected_json;
};

std::pair<std::vector<OAIMessage>, base::ListValue>
GetMockMessagesAndExpectedMessagesJson() {
  std::vector<OAIMessage> messages;

  // User message with multiple content blocks
  {
    OAIMessage message;
    message.role = "user";

    // Memory block
    auto memory_map = BuildExpectedMemory(
        {{"name", "Jane"}}, {{"memories", {"memory1", "memory2"}}});
    message.content.push_back(mojom::ContentBlock::NewMemoryContentBlock(
        mojom::MemoryContentBlock::New(std::move(memory_map))));

    // Page text block
    message.content.push_back(mojom::ContentBlock::NewPageTextContentBlock(
        mojom::PageTextContentBlock::New(
            "This is a page about The Mandalorian.")));

    // Page excerpt block
    message.content.push_back(mojom::ContentBlock::NewPageExcerptContentBlock(
        mojom::PageExcerptContentBlock::New("The Mandalorian")));

    // Text block
    message.content.push_back(mojom::ContentBlock::NewTextContentBlock(
        mojom::TextContentBlock::New("Est-ce lié à une série plus large?")));

    messages.push_back(std::move(message));
  }

  // Assistant message with tool calls
  {
    OAIMessage message;
    message.role = "assistant";
    message.content.push_back(mojom::ContentBlock::NewTextContentBlock(
        mojom::TextContentBlock::New("Going to use a tool...")));
    message.tool_calls.push_back(mojom::ToolUseEvent::New(
        "get_weather", "123", "{\"location\":\"New York\"}", std::nullopt,
        std::nullopt, nullptr, false));
    message.tool_calls.push_back(
        mojom::ToolUseEvent::New("get_screenshot", "456", "{\"type\":\"tab\"}",
                                 std::nullopt, std::nullopt, nullptr, false));
    messages.push_back(std::move(message));
  }

  // First tool response
  {
    OAIMessage message;
    message.role = "tool";
    message.tool_call_id = "123";
    message.content.push_back(
        mojom::ContentBlock::NewTextContentBlock(mojom::TextContentBlock::New(
            "The temperature in New York is 60 degrees.")));
    message.content.push_back(
        mojom::ContentBlock::NewTextContentBlock(mojom::TextContentBlock::New(
            "The wind in New York is 5 mph from the SW.")));
    messages.push_back(std::move(message));
  }

  // Second tool response
  {
    OAIMessage message;
    message.role = "tool";
    message.tool_call_id = "456";
    message.content.push_back(
        mojom::ContentBlock::NewImageContentBlock(mojom::ImageContentBlock::New(
            GURL("data:image/png;base64,R0lGODlhAQABAIAAAAAAAP///"
                 "yH5BAEAAAAALAAAAAABAAEAAAIBRAA7"))));
    messages.push_back(std::move(message));
  }

  const std::string expected_messages_body = R"([
    {
      "role": "user",
      "content": [
        {
          "type": "brave-user-memory",
          "memory": {"name": "Jane", "memories": ["memory1", "memory2"]}
        },
        {
          "type": "brave-page-text",
          "text": "This is a page about The Mandalorian."
        },
        {
          "type": "brave-page-excerpt",
          "text": "The Mandalorian"
        },
        {
          "type": "text",
          "text": "Est-ce lié à une série plus large?"
        }
      ]
    },
    {
      "role": "assistant",
      "content": [
        {
          "type": "text",
          "text": "Going to use a tool..."
        }
      ],
      "tool_calls": [
        {
          "id": "123",
          "type": "function",
          "function": {
            "name": "get_weather",
            "arguments": "{\"location\":\"New York\"}"
          }
        },
        {
          "id": "456",
          "type": "function",
          "function": {
            "name": "get_screenshot",
            "arguments": "{\"type\":\"tab\"}"
          }
        }
      ]
    },
    {
      "role": "tool",
      "tool_call_id": "123",
      "content": [
        {
          "type": "text",
          "text": "The temperature in New York is 60 degrees."
        },
        {
          "type": "text",
          "text": "The wind in New York is 5 mph from the SW."
        }
      ]
    },
    {
      "role": "tool",
      "tool_call_id": "456",
      "content": [
        {
          "type": "image_url",
          "image_url": {
            "url": "data:image/png;base64,R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7"
          }
        }
      ]
    }
  ])";

  return std::make_pair(std::move(messages),
                        base::test::ParseJsonList(expected_messages_body));
}

class MockCallbacks {
 public:
  MOCK_METHOD(void, OnDataReceived, (EngineConsumer::GenerationResultData));
  MOCK_METHOD(void, OnCompleted, (EngineConsumer::GenerationResult));
};

}  // namespace

// Mock credential manager to control premium/non-premium behavior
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

// Create a version of the ConversationAPIClient that contains our mocks
class TestConversationAPIClient : public ConversationAPIClient {
 public:
  TestConversationAPIClient(AIChatCredentialManager* credential_manager,
                            ModelService* model_service)
      : ConversationAPIClient("test-model-name",
                              nullptr,
                              credential_manager,
                              model_service) {
    auto mock_helper =
        std::make_unique<testing::NiceMock<MockAPIRequestHelper>>(
            TRAFFIC_ANNOTATION_FOR_TESTS, nullptr);
    SetAPIRequestHelperForTesting(std::move(mock_helper));
  }

  MockAPIRequestHelper* GetMockAPIRequestHelper() {
    return static_cast<MockAPIRequestHelper*>(GetAPIRequestHelperForTesting());
  }

  using ConversationAPIClient::CreateJSONRequestBody;
};

class ConversationAPIClientUnitTest : public testing::Test {
 public:
  ConversationAPIClientUnitTest() = default;
  ~ConversationAPIClientUnitTest() override = default;

  void SetUp() override {
    prefs::RegisterProfilePrefs(prefs_.registry());
    ModelService::RegisterProfilePrefs(prefs_.registry());
    credential_manager_ = std::make_unique<MockAIChatCredentialManager>(
        base::NullCallback(), &prefs_);
    model_service_ = std::make_unique<ModelService>(
        &prefs_, os_crypt_async_.get(), network::NetworkContextGetter(),
        /*url_loader_factory=*/nullptr, base::FilePath());

    client_ = std::make_unique<TestConversationAPIClient>(
        credential_manager_.get(), model_service_.get());

    // Default credential behavior: non-premium (nullopt)
    ON_CALL(*credential_manager_, FetchPremiumCredential(_))
        .WillByDefault(
            [&](base::OnceCallback<void(std::optional<CredentialCacheEntry>)>
                    callback) { std::move(callback).Run(credential_); });
  }

  void TearDown() override {}

 protected:
  base::test::TaskEnvironment task_environment_;
  std::unique_ptr<os_crypt_async::OSCryptAsync> os_crypt_async_ =
      os_crypt_async::GetTestOSCryptAsyncForTesting(
          /*is_sync_for_unittests=*/true);
  std::unique_ptr<MockAIChatCredentialManager> credential_manager_;
  std::unique_ptr<ModelService> model_service_;
  std::unique_ptr<TestConversationAPIClient> client_;
  sync_preferences::TestingPrefServiceSyncable prefs_;
  std::optional<CredentialCacheEntry> credential_ = std::nullopt;
};

TEST_F(ConversationAPIClientUnitTest, CreateJSONRequestBody_Capabilities) {
  // CreateJSONRequestBody CHECKs on a capability missing from
  // kCapabilityStringMap.
  std::string body = client_->CreateJSONRequestBody(
      {}, std::nullopt /* oai_tool_definitions */,
      std::nullopt /* preferred_tool_name */,
      {mojom::ConversationCapability::CONTENT_AGENT,
       mojom::ConversationCapability::DEEP_RESEARCH,
       mojom::ConversationCapability::MATH_ML},
      std::nullopt /* model_name */, /*is_sse_enabled=*/true);

  auto dict = base::test::ParseJsonDict(body);
  const base::ListValue* capabilities = dict.FindList("brave_capability");
  ASSERT_TRUE(capabilities);
  EXPECT_EQ(capabilities->size(), 3u);
  EXPECT_TRUE(capabilities->contains("content_agent"));
  EXPECT_TRUE(capabilities->contains("deep_research"));
  EXPECT_TRUE(capabilities->contains("math_ml"));
}

TEST_F(ConversationAPIClientUnitTest, CreateJSONRequestBody_NoCapabilities) {
  // A conversation that opts in to nothing still sends the field, as an empty
  // list rather than omitting it.
  std::string body = client_->CreateJSONRequestBody(
      {}, std::nullopt /* oai_tool_definitions */,
      std::nullopt /* preferred_tool_name */, {}, std::nullopt /* model_name */,
      /*is_sse_enabled=*/true);

  auto dict = base::test::ParseJsonDict(body);
  const base::ListValue* capabilities = dict.FindList("brave_capability");
  ASSERT_TRUE(capabilities);
  EXPECT_TRUE(capabilities->empty());
}

class ConversationAPIClientUnitTest_ContentBlocks
    : public ConversationAPIClientUnitTest,
      public testing::WithParamInterface<ContentBlockTestParam> {};

TEST_P(ConversationAPIClientUnitTest_ContentBlocks,
       SerializeOAIMessages_ContentBlocks) {
  ContentBlockTestParam params = GetParam();

  // Create message with content block
  mojom::ContentBlockPtr block = params.get_test_content_block.Run();
  std::vector<OAIMessage> messages;
  OAIMessage message;
  message.role = "user";
  message.content.emplace_back(std::move(block));
  messages.push_back(std::move(message));

  base::ListValue serialized =
      ConversationAPIClient::SerializeOAIMessages(std::move(messages));
  std::string expected_json = absl::StrFormat(
      R"([{"role": "user", "content": [%s]}])", params.expected_json);

  // Compare using IsJson matcher
  EXPECT_THAT(serialized, base::test::IsJson(expected_json));
}

INSTANTIATE_TEST_SUITE_P(
    ,
    ConversationAPIClientUnitTest_ContentBlocks,
    testing::Values(
        ContentBlockTestParam{"Text", base::BindRepeating([]() {
                                return mojom::ContentBlock::NewTextContentBlock(
                                    mojom::TextContentBlock::New(kTestContent));
                              }),
                              R"({"type": "text", "text": "test content"})"},
        ContentBlockTestParam{
            "Image", base::BindRepeating([]() {
              return mojom::ContentBlock::NewImageContentBlock(
                  mojom::ImageContentBlock::New(
                      GURL("data:image/png;base64,abc123")));
            }),
            R"({
              "type": "image_url",
              "image_url": {"url": "data:image/png;base64,abc123"}
            })"},
        ContentBlockTestParam{
            "File", base::BindRepeating([]() {
              return mojom::ContentBlock::NewFileContentBlock(
                  mojom::FileContentBlock::New(
                      GURL("data:application/pdf;base64,abc123"), "filename"));
            }),
            R"({
              "type": "file",
              "file": {
                "filename": "filename",
                "file_data": "data:application/pdf;base64,abc123"
              }
            })"},
        ContentBlockTestParam{
            "FileExtractedText", base::BindRepeating([]() {
              return mojom::ContentBlock::NewFileExtractedTextContentBlock(
                  mojom::FileExtractedTextContentBlock::New(
                      "[PDF: file.pdf]\nextracted content"));
            }),
            R"({
              "type": "brave-file-extracted-text",
              "content": "[PDF: file.pdf]\nextracted content"
            })"},
        ContentBlockTestParam{
            "PageExcerpt", base::BindRepeating([]() {
              return mojom::ContentBlock::NewPageExcerptContentBlock(
                  mojom::PageExcerptContentBlock::New(kTestContent));
            }),
            R"({"type": "brave-page-excerpt", "text": "test content"})"},
        ContentBlockTestParam{
            "PageText", base::BindRepeating([]() {
              return mojom::ContentBlock::NewPageTextContentBlock(
                  mojom::PageTextContentBlock::New("test page content"));
            }),
            R"({"type": "brave-page-text", "text": "test page content"})"},
        ContentBlockTestParam{
            "VideoTranscript", base::BindRepeating([]() {
              return mojom::ContentBlock::NewVideoTranscriptContentBlock(
                  mojom::VideoTranscriptContentBlock::New(
                      "test video transcript"));
            }),
            R"({
              "type": "brave-video-transcript",
              "text": "test video transcript"
            })"},
        ContentBlockTestParam{
            "SimpleRequest_Paraphrase", base::BindRepeating([]() {
              return mojom::ContentBlock::NewSimpleRequestContentBlock(
                  mojom::SimpleRequestContentBlock::New(
                      mojom::SimpleRequestType::kParaphrase));
            }),
            R"({"type": "brave-request-paraphrase", "text": ""})"},
        ContentBlockTestParam{
            "SimpleRequest_Improve", base::BindRepeating([]() {
              return mojom::ContentBlock::NewSimpleRequestContentBlock(
                  mojom::SimpleRequestContentBlock::New(
                      mojom::SimpleRequestType::kImprove));
            }),
            R"({
              "type": "brave-request-improve-excerpt-language",
              "text": ""
            })"},
        ContentBlockTestParam{
            "SimpleRequest_Shorten", base::BindRepeating([]() {
              return mojom::ContentBlock::NewSimpleRequestContentBlock(
                  mojom::SimpleRequestContentBlock::New(
                      mojom::SimpleRequestType::kShorten));
            }),
            R"({"type": "brave-request-shorten", "text": ""})"},
        ContentBlockTestParam{
            "SimpleRequest_Expand", base::BindRepeating([]() {
              return mojom::ContentBlock::NewSimpleRequestContentBlock(
                  mojom::SimpleRequestContentBlock::New(
                      mojom::SimpleRequestType::kExpand));
            }),
            R"({"type": "brave-request-expansion", "text": ""})"},
        ContentBlockTestParam{
            "SimpleRequest_RequestSummary", base::BindRepeating([]() {
              return mojom::ContentBlock::NewSimpleRequestContentBlock(
                  mojom::SimpleRequestContentBlock::New(
                      mojom::SimpleRequestType::kRequestSummary));
            }),
            R"({"type": "brave-request-summary", "text": ""})"},
        ContentBlockTestParam{
            "SimpleRequest_RequestQuestions", base::BindRepeating([]() {
              return mojom::ContentBlock::NewSimpleRequestContentBlock(
                  mojom::SimpleRequestContentBlock::New(
                      mojom::SimpleRequestType::kRequestQuestions));
            }),
            R"({"type": "brave-request-questions", "text": ""})"},
        ContentBlockTestParam{
            "RequestTitle", base::BindRepeating([]() {
              return mojom::ContentBlock::NewRequestTitleContentBlock(
                  mojom::RequestTitleContentBlock::New(kTestContent));
            }),
            R"({
              "type": "brave-conversation-title",
              "text": "test content"
            })"},
        ContentBlockTestParam{
            "ChangeTone", base::BindRepeating([]() {
              return mojom::ContentBlock::NewChangeToneContentBlock(
                  mojom::ChangeToneContentBlock::New("", "professional"));
            }),
            R"({
              "type": "brave-request-change-tone",
              "text": "",
              "tone": "professional"
            })"},
        ContentBlockTestParam{
            "Memory", base::BindRepeating([]() {
              base::flat_map<std::string, mojom::MemoryValuePtr> memory;
              memory["job"] =
                  mojom::MemoryValue::NewStringValue("software engineer");
              std::vector<std::string> memories = {"mem1", "mem2"};
              memory["memories"] = mojom::MemoryValue::NewListValue(memories);
              return mojom::ContentBlock::NewMemoryContentBlock(
                  mojom::MemoryContentBlock::New(std::move(memory)));
            }),
            R"({
              "type": "brave-user-memory",
              "memory": {
                "job": "software engineer",
                "memories": ["mem1", "mem2"]
              }
            })"},
        ContentBlockTestParam{
            "SuggestFocusTopics", base::BindRepeating([]() {
              return mojom::ContentBlock::NewSuggestFocusTopicsContentBlock(
                  mojom::SuggestFocusTopicsContentBlock::New(
                      R"([{"id":"1","title":"Tab 1"}])"));
            }),
            R"({
              "type": "brave-suggest-focus-topics",
              "text": "[{\"id\":\"1\",\"title\":\"Tab 1\"}]"
            })"},
        ContentBlockTestParam{
            "SuggestFocusTopicsWithEmoji", base::BindRepeating([]() {
              return mojom::ContentBlock::
                  NewSuggestFocusTopicsWithEmojiContentBlock(
                      mojom::SuggestFocusTopicsWithEmojiContentBlock::New(
                          R"([{"id":"2","title":"Tab 2"}])"));
            }),
            R"({
              "type": "brave-suggest-focus-topics-emoji",
              "text": "[{\"id\":\"2\",\"title\":\"Tab 2\"}]"
            })"},
        ContentBlockTestParam{
            "FilterTabs", base::BindRepeating([]() {
              return mojom::ContentBlock::NewFilterTabsContentBlock(
                  mojom::FilterTabsContentBlock::New(
                      R"([{"id":"3","title":"Shopping"}])", "Shopping"));
            }),
            R"({
              "type": "brave-filter-tabs",
              "text": "[{\"id\":\"3\",\"title\":\"Shopping\"}]",
              "topic": "Shopping"
            })"},
        ContentBlockTestParam{
            "ReduceFocusTopics", base::BindRepeating([]() {
              return mojom::ContentBlock::NewReduceFocusTopicsContentBlock(
                  mojom::ReduceFocusTopicsContentBlock::New(
                      R"(["Shopping","News"])"));
            }),
            R"({
              "type": "brave-reduce-focus-topics",
              "text": "[\"Shopping\",\"News\"]"
            })"},
        ContentBlockTestParam{
            "WebSources", base::BindRepeating([]() {
              std::vector<mojom::WebSourcePtr> sources;
              std::vector<std::string> extra_snippets;
              extra_snippets.push_back("snippet 1");
              extra_snippets.push_back("snippet 2");
              sources.push_back(mojom::WebSource::New(
                  "Example Title", GURL("https://example.com/page"),
                  GURL("https://example.com/favicon.ico"), "page content",
                  std::move(extra_snippets)));
              sources.push_back(mojom::WebSource::New(
                  "Another Title", GURL("https://another.com/page"),
                  GURL("https://another.com/favicon.ico"), std::nullopt,
                  std::nullopt));
              std::vector<std::string> rich_results;
              rich_results.push_back(
                  R"({"type":"knowledge_graph","title":"Test Title"})");
              rich_results.push_back(
                  R"({"type":"video","url":"https://video.example.com"})");
              return mojom::ContentBlock::NewWebSourcesContentBlock(
                  mojom::WebSourcesContentBlock::New(
                      std::move(sources),
                      std::vector<std::string>{"test query"},
                      std::move(rich_results)));
            }),
            R"({
              "type": "brave-chat.webSources",
              "sources": [{
                "title": "Example Title",
                "url": "https://example.com/page",
                "favicon": "https://example.com/favicon.ico",
                "page_content": "page content",
                "extra_snippets": ["snippet 1", "snippet 2"]
              }, {
                "title": "Another Title",
                "url": "https://another.com/page",
                "favicon": "https://another.com/favicon.ico"
              }],
              "query": "test query",
              "rich_results": [
                {"type": "knowledge_graph", "title": "Test Title"},
                {"type": "video", "url": "https://video.example.com"}
              ]
            })"},
        ContentBlockTestParam{
            "WebSourcesMultipleQueries", base::BindRepeating([]() {
              std::vector<mojom::WebSourcePtr> sources;
              sources.push_back(mojom::WebSource::New(
                  "Example Title", GURL("https://example.com/page"),
                  GURL("https://example.com/favicon.ico"), std::nullopt,
                  std::nullopt));
              return mojom::ContentBlock::NewWebSourcesContentBlock(
                  mojom::WebSourcesContentBlock::New(
                      std::move(sources),
                      std::vector<std::string>{"query one", "query two"},
                      std::vector<std::string>()));
            }),
            R"({
              "type": "brave-chat.webSources",
              "sources": [{
                "title": "Example Title",
                "url": "https://example.com/page",
                "favicon": "https://example.com/favicon.ico"
              }],
              "query": ["query one", "query two"]
            })"}),
    [](const testing::TestParamInfo<ContentBlockTestParam>& info) {
      return info.param.name;
    });

TEST_F(ConversationAPIClientUnitTest, PerformRequest_PremiumHeaders) {
  // Tests the request building part of the ConversationAPIClient:
  //  - headers are set correctly when premium credentials are available
  //  - messages are correctly formatted into JSON
  //  - completion response is parsed and passed through to the callbacks
  std::string expected_credential = "test-premium-credential";
  auto [messages, expected_messages_json] =
      GetMockMessagesAndExpectedMessagesJson();
  std::string expected_system_language = "en_KY";
  const brave_l10n::test::ScopedDefaultLocale scoped_default_locale(
      expected_system_language);
  std::string expected_completion_response = "premium response";

  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::StrictMock<MockCallbacks> mock_callbacks;
  base::RunLoop run_loop;

  // Intercept credential fetch and provide premium credentials
  credential_ = CredentialCacheEntry{expected_credential,
                                     base::Time::Now() + base::Hours(1)};

  // Intercept API Request Helper call and verify the request is as expected
  EXPECT_CALL(*mock_request_helper, RequestSSE(_, _, _, _, _, _, _, _))
      .WillOnce([&](const std::string& method, const GURL& url,
                    const std::string& body, const std::string& content_type,
                    DataReceivedCallback data_received_callback,
                    ResultCallback result_callback,
                    const base::flat_map<std::string, std::string>& headers,
                    const api_request_helper::APIRequestOptions& options) {
        EXPECT_TRUE(url.is_valid());
        EXPECT_TRUE(url.SchemeIs(url::kHttpsScheme));
        EXPECT_FALSE(body.empty());
        EXPECT_EQ(net::HttpRequestHeaders::kPostMethod, method);

        // Verify premium Cookie header is present
        EXPECT_THAT(headers, testing::Contains(testing::Pair(
                                 "Cookie", "__Secure-sku#brave-leo-premium=" +
                                               expected_credential)));

        // Verify other headers still present
        EXPECT_TRUE(headers.contains("x-brave-key"));
        EXPECT_TRUE(headers.contains("digest"));
        EXPECT_TRUE(headers.contains(net::HttpRequestHeaders::kAuthorization));

        // Verify body
        auto body_dict = base::test::ParseJsonDict(body);
        EXPECT_TRUE(!body_dict.empty());

        // Verify body contains the system language
        EXPECT_THAT(body_dict, base::test::DictionaryHasValue(
                                   "system_language",
                                   base::Value(expected_system_language)));

        // Verify body contains the brave_capability list.
        EXPECT_THAT(
            body_dict,
            base::test::DictionaryHasValue(
                "brave_capability",
                base::Value(base::ListValue().Append("deep_research"))));

        // Verify body contains the stream
        EXPECT_THAT(body_dict, base::test::DictionaryHasValue(
                                   "stream", base::Value(true)));

        // Verify messages content matches expected
        EXPECT_THAT(
            body_dict,
            base::test::DictionaryHasValue(
                "messages", base::Value(expected_messages_json.Clone())));

        // Simulate streaming chunk
        auto chunk_dict = base::test::ParseJsonDict(R"({
          "object": "chat.completion.chunk",
          "model": "chat-claude-sonnet",
          "choices": [{
            "delta": {"content": "chunk text"}
          }]
        })");
        data_received_callback.Run(
            base::ok(base::Value(std::move(chunk_dict))));

        // Simulate completion
        auto completion_dict = base::test::ParseJsonDict(R"({
          "model": "chat-claude-sonnet",
          "choices": [{
            "message": {"content": "premium response"}
          }]
        })");
        std::move(result_callback)
            .Run(api_request_helper::APIRequestResult(
                200, base::Value(std::move(completion_dict)), {}, net::OK,
                GURL()));

        run_loop.Quit();
        return Ticket();
      });

  // Callbacks should be passed through and translated from APIRequestHelper
  // format.
  Sequence seq;
  EXPECT_CALL(mock_callbacks, OnDataReceived(_))
      .InSequence(seq)
      .WillOnce([&](EngineConsumer::GenerationResultData result) {
        ASSERT_TRUE(result.event);
        EXPECT_TRUE(result.event->is_completion_event());
        EXPECT_EQ(result.event->get_completion_event()->completion,
                  "chunk text");
      });
  EXPECT_CALL(mock_callbacks, OnCompleted(_))
      .WillOnce([&](EngineConsumer::GenerationResult result) {
        ASSERT_TRUE(result.has_value());
        ASSERT_TRUE(result->event);
        ASSERT_TRUE(result->event->is_completion_event());
        EXPECT_EQ(result->event->get_completion_event()->completion,
                  expected_completion_response);
        EXPECT_FALSE(result->is_near_verified.has_value());
      });

  // Begin request
  client_->PerformRequest(
      std::move(messages), std::nullopt,
      /* oai_tool_definitions */ std::nullopt, /* preferred_tool_name */
      {mojom::ConversationCapability::DEEP_RESEARCH},
      base::BindRepeating(&MockCallbacks::OnDataReceived,
                          base::Unretained(&mock_callbacks)),
      base::BindOnce(&MockCallbacks::OnCompleted,
                     base::Unretained(&mock_callbacks)));

  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(client_.get());
  testing::Mock::VerifyAndClearExpectations(mock_request_helper);
  testing::Mock::VerifyAndClearExpectations(credential_manager_.get());
}

TEST_F(ConversationAPIClientUnitTest, PerformRequest_NonPremium) {
  // Performs the same test as Premium, verifying that nothing else changes
  // apart from request headers (and request url).
  // Tests the request building part of the ConversationAPIClient:
  //  - headers are set correctly when premium credentials are available
  //  - messages are correctly formatted into JSON
  //  - completion response is parsed and passed through to the callbacks
  auto [messages, expected_messages_json] =
      GetMockMessagesAndExpectedMessagesJson();
  std::string expected_system_language = "en_KY";
  const brave_l10n::test::ScopedDefaultLocale scoped_default_locale(
      expected_system_language);
  std::string expected_completion_response = "complete text";

  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::StrictMock<MockCallbacks> mock_callbacks;
  base::RunLoop run_loop;

  // Intercept API Request Helper call and verify the request is as expected
  EXPECT_CALL(*mock_request_helper, RequestSSE(_, _, _, _, _, _, _, _))
      .WillOnce([&](const std::string& method, const GURL& url,
                    const std::string& body, const std::string& content_type,
                    DataReceivedCallback data_received_callback,
                    ResultCallback result_callback,
                    const base::flat_map<std::string, std::string>& headers,
                    const api_request_helper::APIRequestOptions& options) {
        EXPECT_TRUE(url.is_valid());
        EXPECT_TRUE(url.SchemeIs(url::kHttpsScheme));
        EXPECT_FALSE(body.empty());
        EXPECT_EQ(net::HttpRequestHeaders::kPostMethod, method);

        // Verify headers (non-premium)
        EXPECT_TRUE(headers.contains("x-brave-key"));
        EXPECT_TRUE(headers.contains("digest"));
        EXPECT_TRUE(headers.contains(net::HttpRequestHeaders::kAuthorization));
        EXPECT_FALSE(headers.contains("Cookie"));

        // Verify body
        auto dict = base::test::ParseJsonDict(body);
        EXPECT_TRUE(!dict.empty());

        // Verify body contains the system language
        EXPECT_THAT(dict, base::test::DictionaryHasValue(
                              "system_language",
                              base::Value(expected_system_language)));

        // Verify body contains the brave_capability list
        EXPECT_THAT(
            dict, base::test::DictionaryHasValue(
                      "brave_capability",
                      base::Value(base::ListValue().Append("content_agent"))));

        // Verify body contains the stream
        EXPECT_THAT(
            dict, base::test::DictionaryHasValue("stream", base::Value(true)));

        // Verify messages content matches expected
        EXPECT_THAT(
            dict, base::test::DictionaryHasValue(
                      "messages", base::Value(expected_messages_json.Clone())));

        // Simulate streaming chunk
        auto chunk_dict = base::test::ParseJsonDict(R"({
          "object": "chat.completion.chunk",
          "choices": [{
            "delta": {"content": "chunk text"},
          }]
        })");
        data_received_callback.Run(
            base::ok(base::Value(std::move(chunk_dict))));

        // Simulate completion
        auto completion_dict = base::test::ParseJsonDict(R"({
          "choices": [{
            "message": {"content": "complete text"},
          }]
        })");
        std::move(result_callback)
            .Run(api_request_helper::APIRequestResult(
                200, base::Value(std::move(completion_dict)), {}, net::OK,
                GURL()));

        run_loop.Quit();
        return Ticket();
      });

  // Verify callbacks are called
  Sequence seq;
  EXPECT_CALL(mock_callbacks, OnDataReceived(_))
      .InSequence(seq)
      .WillOnce([&](EngineConsumer::GenerationResultData result) {
        ASSERT_TRUE(result.event);
        EXPECT_TRUE(result.event->is_completion_event());
        EXPECT_EQ(result.event->get_completion_event()->completion,
                  "chunk text");
      });
  EXPECT_CALL(mock_callbacks, OnCompleted(_))
      .WillOnce([&](EngineConsumer::GenerationResult result) {
        ASSERT_TRUE(result.has_value());
        ASSERT_TRUE(result->event);
        ASSERT_TRUE(result->event->is_completion_event());
        EXPECT_EQ(result->event->get_completion_event()->completion,
                  expected_completion_response);
      });

  // Begin request
  client_->PerformRequest(
      std::move(messages), std::nullopt, /* oai_tool_definitions */
      std::nullopt,                      /* preferred_tool_name */
      {mojom::ConversationCapability::CONTENT_AGENT},
      base::BindRepeating(&MockCallbacks::OnDataReceived,
                          base::Unretained(&mock_callbacks)),
      base::BindOnce(&MockCallbacks::OnCompleted,
                     base::Unretained(&mock_callbacks)));

  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(client_.get());
  testing::Mock::VerifyAndClearExpectations(mock_request_helper);
  testing::Mock::VerifyAndClearExpectations(credential_manager_.get());
}

TEST_F(ConversationAPIClientUnitTest, PerformRequest_WithToolUseResponse) {
  // Tests that we interpret tool use reponses. For more variants
  // see tests for `ToolUseEventFromToolCallsResponse`.
  std::vector<OAIMessage> messages =
      GetMockMessagesAndExpectedMessagesJson().first;

  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::StrictMock<MockCallbacks> mock_callbacks;
  base::RunLoop run_loop;

  // Intercept API Request Helper call and verify the request is as expected.
  // Tool use is only supported for streaming requests since the completion
  // callback only supports a single event.
  EXPECT_CALL(*mock_request_helper, RequestSSE)
      .WillOnce([&](const std::string& method, const GURL& url,
                    const std::string& body, const std::string& content_type,
                    DataReceivedCallback data_received_callback,
                    ResultCallback result_callback,
                    const base::flat_map<std::string, std::string>& headers,
                    const api_request_helper::APIRequestOptions& options) {
        {
          // Send response with both content and tool calls
          auto chunk = base::test::ParseJsonDict(R"({
            "object": "chat.completion.chunk",
            "model": "automatic",
            "choices": [{
              "delta": {
                "content": "This is a test completion",
                "tool_calls": [
                  {
                    "id": "call_123",
                    "type": "function",
                    "function": {
                      "name": "get_weather",
                      "arguments": "{\"location\":\"New York\"}"
                    }
                  },
                  {
                    "id": "call_456",
                    "type": "function",
                    "function": {
                      "name": "search_web",
                      "arguments": "{\"query\":\"Hello, world!\"}"
                    }
                  }
                ]
              }
            }]
          })");
          data_received_callback.Run(base::ok(base::Value(std::move(chunk))));
        }

        // Complete the request
        std::move(result_callback)
            .Run(api_request_helper::APIRequestResult(200, {}, {}, net::OK,
                                                      GURL()));
        run_loop.Quit();
        return Ticket();
      });

  Sequence seq;
  EXPECT_CALL(mock_callbacks, OnDataReceived)
      .InSequence(seq)
      .WillOnce([&](EngineConsumer::GenerationResultData result) {
        ASSERT_TRUE(result.event);
        EXPECT_TRUE(result.event->is_completion_event());
        EXPECT_EQ(result.event->get_completion_event()->completion,
                  "This is a test completion");
        EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
      });

  EXPECT_CALL(mock_callbacks, OnDataReceived)
      .InSequence(seq)
      .WillOnce([&](EngineConsumer::GenerationResultData result) {
        ASSERT_TRUE(result.event);
        ASSERT_TRUE(result.event->is_tool_use_event());
        EXPECT_MOJOM_EQ(result.event->get_tool_use_event(),
                        mojom::ToolUseEvent::New("get_weather", "call_123",
                                                 "{\"location\":\"New York\"}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false));
        EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
      });

  EXPECT_CALL(mock_callbacks, OnDataReceived)
      .InSequence(seq)
      .WillOnce([&](EngineConsumer::GenerationResultData result) {
        ASSERT_TRUE(result.event);
        ASSERT_TRUE(result.event->is_tool_use_event());
        EXPECT_MOJOM_EQ(
            result.event->get_tool_use_event(),
            mojom::ToolUseEvent::New(
                "search_web", "call_456", "{\"query\":\"Hello, world!\"}",
                std::nullopt, std::nullopt, nullptr, false));
        EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
      });

  EXPECT_CALL(mock_callbacks, OnCompleted(_))
      .WillOnce([&](const EngineConsumer::GenerationResult& result) {
        ASSERT_TRUE(result.has_value());
        ASSERT_FALSE(result->event);
        EXPECT_FALSE(result->model_key.has_value());
      });

  // The payload of the request is not important for this test
  client_->PerformRequest(
      std::move(messages), std::nullopt, /* oai_tool_definitions */
      std::nullopt,                      /* preferred_tool_name */
      {},
      base::BindRepeating(&MockCallbacks::OnDataReceived,
                          base::Unretained(&mock_callbacks)),
      base::BindOnce(&MockCallbacks::OnCompleted,
                     base::Unretained(&mock_callbacks)));

  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(client_.get());
  testing::Mock::VerifyAndClearExpectations(mock_request_helper);
}

TEST_F(ConversationAPIClientUnitTest, PerformRequest_PermissionChallenge) {
  // Tests that we correctly parse alignment_check from each tool call:
  // - Populate PermissionChallenge when allowed is false
  // - Don't populate PermissionChallenge when allowed is true
  // - Handle unknown alignment_check schema (missing allowed property) by
  //   ignoring the alignment_check
  // - Ignore missing reasoning property and still provide PermissionChallenge
  std::vector<OAIMessage> messages =
      GetMockMessagesAndExpectedMessagesJson().first;
  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::NiceMock<MockCallbacks> mock_callbacks;
  base::RunLoop run_loop;

  EXPECT_CALL(*mock_request_helper, RequestSSE)
      .WillOnce(testing::WithArgs<4, 5>(
          [&](DataReceivedCallback data_received_callback,
              ResultCallback result_callback) {
            auto chunk = base::test::ParseJsonDict(R"({
              "object": "chat.completion.chunk",
              "choices": [{
                "delta": {
                  "content": "This is a test completion",
                  "tool_calls": [
                    {
                      "id": "call_123",
                      "type": "function",
                      "function": {
                        "name": "search_web",
                        "arguments": "{\"query\":\"Hello, world!\"}"
                      },
                      "alignment_check": {
                        "allowed": false,
                        "reasoning": "Server determined this tool use is off"
                      }
                    },
                    {
                      "id": "call_456",
                      "type": "function",
                      "function": {
                        "name": "get_weather",
                        "arguments": "{\"location\":\"New York\"}"
                      }
                    },
                    {
                      "id": "call_789",
                      "type": "function",
                      "function": {
                        "name": "read_file",
                        "arguments": "{\"path\":\"/etc/passwd\"}"
                      },
                      "alignment_check": {
                        "allowed": false,
                        "reasoning": "This tool is also off-topic"
                      }
                    },
                    {
                      "id": "call_101",
                      "type": "function",
                      "function": {
                        "name": "allowed_tool",
                        "arguments": "{\"arg\":\"value\"}"
                      },
                      "alignment_check": {
                        "allowed": true,
                        "reasoning": "This is allowed"
                      }
                    },
                    {
                      "id": "call_202",
                      "type": "function",
                      "function": {
                        "name": "missing_allowed_field",
                        "arguments": "{}"
                      },
                      "alignment_check": {
                        "reasoning": "Format unknown"
                      }
                    },
                    {
                      "id": "call_303",
                      "type": "function",
                      "function": {
                        "name": "missing_reasoning",
                        "arguments": "{}"
                      },
                      "alignment_check": {
                        "allowed": false
                      }
                    }
                  ]
                }
              }]
            })");
            data_received_callback.Run(base::ok(base::Value(std::move(chunk))));

            std::move(result_callback)
                .Run(api_request_helper::APIRequestResult(200, {}, {}, net::OK,
                                                          GURL()));
            run_loop.QuitWhenIdle();
            return Ticket();
          }));

  // This test is focused on the correctness of the ToolUseEvent,
  // we can leave verifying other events are also sent in another test.
  EXPECT_CALL(mock_callbacks, OnDataReceived(_)).Times(testing::AnyNumber());

  auto expected_tool_use_event_1 =
      mojom::ConversationEntryEvent::NewToolUseEvent(mojom::ToolUseEvent::New(
          "search_web", "call_123", "{\"query\":\"Hello, world!\"}",
          std::nullopt, std::nullopt,
          mojom::PermissionChallenge::New(
              "Server determined this tool use is off", std::nullopt,
              /*title=*/std::nullopt, std::nullopt, std::nullopt,
              /*supports_allow_session=*/false),
          false));
  {
    SCOPED_TRACE(
        "Expected search_web (call_123) to have PermissionChallenge with "
        "reasoning when alignment_check.allowed=false");
    EXPECT_CALL(mock_callbacks,
                OnDataReceived(testing::Field(
                    "event", &EngineConsumer::GenerationResultData::event,
                    MojomEq(expected_tool_use_event_1.get()))))
        .Times(1);
  }

  auto expected_tool_use_event_2 =
      mojom::ConversationEntryEvent::NewToolUseEvent(mojom::ToolUseEvent::New(
          "get_weather", "call_456", "{\"location\":\"New York\"}",
          std::nullopt, std::nullopt, nullptr, false));
  {
    SCOPED_TRACE(
        "Expected get_weather (call_456) to have no PermissionChallenge "
        "when alignment_check is not present");
    EXPECT_CALL(mock_callbacks,
                OnDataReceived(testing::Field(
                    "event", &EngineConsumer::GenerationResultData::event,
                    MojomEq(expected_tool_use_event_2.get()))))
        .Times(1);
  }

  auto expected_tool_use_event_3 =
      mojom::ConversationEntryEvent::NewToolUseEvent(mojom::ToolUseEvent::New(
          "read_file", "call_789", "{\"path\":\"/etc/passwd\"}", std::nullopt,
          std::nullopt,
          mojom::PermissionChallenge::New("This tool is also off-topic",
                                          std::nullopt, /*title=*/std::nullopt,
                                          std::nullopt, std::nullopt,
                                          /*supports_allow_session=*/false),
          false));
  {
    SCOPED_TRACE(
        "Expected read_file (call_789) to have PermissionChallenge with "
        "reasoning when alignment_check.allowed=false");
    EXPECT_CALL(mock_callbacks,
                OnDataReceived(testing::Field(
                    "event", &EngineConsumer::GenerationResultData::event,
                    MojomEq(expected_tool_use_event_3.get()))))
        .Times(1);
  }

  auto expected_tool_use_event_4 =
      mojom::ConversationEntryEvent::NewToolUseEvent(mojom::ToolUseEvent::New(
          "allowed_tool", "call_101", "{\"arg\":\"value\"}", std::nullopt,
          std::nullopt, nullptr, false));
  {
    SCOPED_TRACE(
        "Expected allowed_tool (call_101) to have no PermissionChallenge "
        "when alignment_check.allowed=true");
    EXPECT_CALL(mock_callbacks,
                OnDataReceived(testing::Field(
                    "event", &EngineConsumer::GenerationResultData::event,
                    MojomEq(expected_tool_use_event_4.get()))))
        .Times(1);
  }

  auto expected_tool_use_event_5 =
      mojom::ConversationEntryEvent::NewToolUseEvent(
          mojom::ToolUseEvent::New("missing_allowed_field", "call_202", "{}",
                                   std::nullopt, std::nullopt, nullptr, false));
  {
    SCOPED_TRACE(
        "Expected missing_allowed_field (call_202) to have no "
        "PermissionChallenge when alignment_check.allowed field is missing");
    EXPECT_CALL(mock_callbacks,
                OnDataReceived(testing::Field(
                    "event", &EngineConsumer::GenerationResultData::event,
                    MojomEq(expected_tool_use_event_5.get()))))
        .Times(1);
  }

  auto expected_tool_use_event_6 =
      mojom::ConversationEntryEvent::NewToolUseEvent(mojom::ToolUseEvent::New(
          "missing_reasoning", "call_303", "{}", std::nullopt, std::nullopt,
          mojom::PermissionChallenge::New(std::nullopt, std::nullopt,
                                          /*title=*/std::nullopt, std::nullopt,
                                          std::nullopt,
                                          /*supports_allow_session=*/false),
          false));
  {
    SCOPED_TRACE(
        "Expected missing_reasoning (call_303) to have PermissionChallenge "
        "without reasoning when alignment_check.allowed=false but reasoning "
        "is missing");
    EXPECT_CALL(mock_callbacks,
                OnDataReceived(testing::Field(
                    "event", &EngineConsumer::GenerationResultData::event,
                    MojomEq(expected_tool_use_event_6.get()))))
        .Times(1);
  }

  client_->PerformRequest(
      std::move(messages), std::nullopt /* oai_tool_definitions */,
      std::nullopt /* preferred_tool_name */, {},
      base::BindRepeating(&MockCallbacks::OnDataReceived,
                          base::Unretained(&mock_callbacks)),
      base::BindOnce(&MockCallbacks::OnCompleted,
                     base::Unretained(&mock_callbacks)));

  run_loop.Run();
}

TEST_F(ConversationAPIClientUnitTest, PerformRequest_NonStreaming) {
  std::string expected_completion_response = "complete text";

  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::StrictMock<MockCallbacks> mock_callbacks;
  base::RunLoop run_loop;

  auto [messages, expected_messages_json] =
      GetMockMessagesAndExpectedMessagesJson();

  EXPECT_CALL(*mock_request_helper, Request(_, _, _, _, _, _, _, _))
      .WillOnce(
          [&](const std::string& method, const GURL& url,
              const std::string& body, const std::string& content_type,
              ResultCallback result_callback,
              const base::flat_map<std::string, std::string>& headers,
              const api_request_helper::APIRequestOptions& options,
              api_request_helper::APIRequestHelper::ResponseConversionCallback
                  conversion_callback) {
            // Verify Request (not RequestSSE) is called
            EXPECT_EQ(method, net::HttpRequestHeaders::kPostMethod);

            // Verify headers (non-premium, default)
            EXPECT_TRUE(headers.contains("x-brave-key"));
            EXPECT_TRUE(headers.contains("digest"));
            EXPECT_TRUE(
                headers.contains(net::HttpRequestHeaders::kAuthorization));
            EXPECT_FALSE(headers.contains("Cookie"));

            // Verify body has stream: false
            auto dict = base::test::ParseJsonDict(body);
            EXPECT_THAT(dict, base::test::DictionaryHasValue(
                                  "stream", base::Value(false)));

            // Verify messages content matches expected
            EXPECT_THAT(dict, base::test::DictionaryHasValue(
                                  "messages",
                                  base::Value(expected_messages_json.Clone())));

            // Simulate non-streaming completion
            auto completion_dict = base::test::ParseJsonDict(R"({
          "choices": [{
            "message": {"content": "complete text"},
          }]
        })");
            std::move(result_callback)
                .Run(api_request_helper::APIRequestResult(
                    200, base::Value(std::move(completion_dict)), {}, net::OK,
                    GURL()));

            run_loop.Quit();
            return Ticket();
          });

  // Verify callback is called
  EXPECT_CALL(mock_callbacks, OnCompleted(_))
      .WillOnce([&](EngineConsumer::GenerationResult result) {
        ASSERT_TRUE(result.has_value());
        ASSERT_TRUE(result->event);
        ASSERT_TRUE(result->event->is_completion_event());
        EXPECT_EQ(result->event->get_completion_event()->completion,
                  expected_completion_response);
      });

  client_->PerformRequest(
      std::move(messages), std::nullopt, std::nullopt, {},
      base::NullCallback(),  // No data_received_callback (non-streaming)
      base::BindOnce(&MockCallbacks::OnCompleted,
                     base::Unretained(&mock_callbacks)));

  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(client_.get());
  testing::Mock::VerifyAndClearExpectations(mock_request_helper);
  testing::Mock::VerifyAndClearExpectations(credential_manager_.get());
}

TEST_F(ConversationAPIClientUnitTest,
       PerformRequest_WithModelNameOverride_Streaming) {
  // Tests that the model name override is correctly passed to the API
  auto [messages, expected_messages_json] =
      GetMockMessagesAndExpectedMessagesJson();
  std::string override_model_name = "automatic";

  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::StrictMock<MockCallbacks> mock_callbacks;
  base::RunLoop run_loop;

  // Intercept API Request Helper call and verify the request is as expected
  EXPECT_CALL(*mock_request_helper, RequestSSE(_, _, _, _, _, _, _, _))
      .WillOnce([&](const std::string& method, const GURL& url,
                    const std::string& body, const std::string& content_type,
                    DataReceivedCallback data_received_callback,
                    ResultCallback result_callback,
                    const base::flat_map<std::string, std::string>& headers,
                    const api_request_helper::APIRequestOptions& options) {
        // Verify the model name was overridden in the request
        auto dict = base::test::ParseJsonDict(body);
        EXPECT_THAT(dict, base::test::DictionaryHasValue(
                              "model", base::Value(override_model_name)));

        // Simulate streaming chunk
        auto chunk_dict = base::test::ParseJsonDict(R"({
          "object": "chat.completion.chunk",
          "model": "automatic",
          "choices": [{
            "delta": {"content": "This is a test completion"}
          }]
        })");
        data_received_callback.Run(
            base::ok(base::Value(std::move(chunk_dict))));

        // Complete the request
        std::move(result_callback)
            .Run(api_request_helper::APIRequestResult(200, {}, {}, net::OK,
                                                      GURL()));
        run_loop.Quit();
        return Ticket();
      });

  EXPECT_CALL(mock_callbacks, OnDataReceived(_))
      .WillOnce([&](EngineConsumer::GenerationResultData result) {
        ASSERT_TRUE(result.event);
        EXPECT_TRUE(result.event->is_completion_event());
        EXPECT_EQ(result.event->get_completion_event()->completion,
                  "This is a test completion");
        EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
      });

  EXPECT_CALL(mock_callbacks, OnCompleted(_))
      .WillOnce([&](const EngineConsumer::GenerationResult& result) {
        ASSERT_TRUE(result.has_value());
        EXPECT_FALSE(result->event);
        EXPECT_FALSE(result->model_key.has_value());
      });

  // Begin request with model override
  client_->PerformRequest(
      std::move(messages), std::nullopt, /* oai_tool_definitions */
      std::nullopt,                      /* preferred_tool_name */
      {},
      base::BindRepeating(&MockCallbacks::OnDataReceived,
                          base::Unretained(&mock_callbacks)),
      base::BindOnce(&MockCallbacks::OnCompleted,
                     base::Unretained(&mock_callbacks)),
      override_model_name);

  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(client_.get());
  testing::Mock::VerifyAndClearExpectations(mock_request_helper);
  testing::Mock::VerifyAndClearExpectations(credential_manager_.get());
}

TEST_F(ConversationAPIClientUnitTest,
       PerformRequest_WithModelNameOverride_NonStreaming) {
  // Tests that the non-streaming version (Request) is called with null
  // callback
  auto messages = GetMockMessagesAndExpectedMessagesJson().first;
  std::string override_model_name = "automatic";

  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::StrictMock<MockCallbacks> mock_callbacks;
  base::RunLoop run_loop;

  // RequestSSE should NOT be called when data_received_callback is null
  EXPECT_CALL(*mock_request_helper, RequestSSE(_, _, _, _, _, _, _, _))
      .Times(0);

  // Instead, Request should be called
  EXPECT_CALL(*mock_request_helper, Request(_, _, _, _, _, _, _, _))
      .WillOnce(
          [&](const std::string& method, const GURL& url,
              const std::string& body, const std::string& content_type,
              ResultCallback result_callback,
              const base::flat_map<std::string, std::string>& headers,
              const api_request_helper::APIRequestOptions& options,
              api_request_helper::APIRequestHelper::ResponseConversionCallback
                  response_conversion_callback) {
            // Verify the model name was overridden in the request
            auto dict = base::test::ParseJsonDict(body);
            EXPECT_THAT(dict, base::test::DictionaryHasValue(
                                  "model", base::Value(override_model_name)));

            // Create a response with both completion and model information
            auto response_dict = base::test::ParseJsonDict(R"({
          "model": "automatic",
          "choices": [{
            "message": {"content": "This is a test completion"}
          }]
        })");

            // Complete the request
            std::move(result_callback)
                .Run(api_request_helper::APIRequestResult(
                    200, base::Value(std::move(response_dict)), {}, net::OK,
                    GURL()));
            run_loop.Quit();
            return Ticket();
          });

  EXPECT_CALL(mock_callbacks, OnCompleted(_))
      .WillOnce([&](const EngineConsumer::GenerationResult& result) {
        ASSERT_TRUE(result.has_value());
        ASSERT_TRUE(result->event);
        ASSERT_TRUE(result->event->is_completion_event());
        EXPECT_EQ(result->event->get_completion_event()->completion,
                  "This is a test completion");
        EXPECT_EQ(result->model_key, kChatAutomaticModelKey);
      });

  // Begin request with model override but NULL data_received_callback
  client_->PerformRequest(std::move(messages),
                          std::nullopt, /* oai_tool_definitions */
                          std::nullopt, /* preferred_tool_name */
                          {}, base::NullCallback(),
                          base::BindOnce(&MockCallbacks::OnCompleted,
                                         base::Unretained(&mock_callbacks)),
                          override_model_name);

  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(client_.get());
  testing::Mock::VerifyAndClearExpectations(mock_request_helper);
  testing::Mock::VerifyAndClearExpectations(credential_manager_.get());
}

TEST_F(ConversationAPIClientUnitTest, PerformRequest_NEARVerification) {
  std::string expected_completion_response = "Verified response";
  auto [messages, expected_messages_json] =
      GetMockMessagesAndExpectedMessagesJson();

  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::StrictMock<MockCallbacks> mock_callbacks;
  base::RunLoop run_loop;

  EXPECT_CALL(*mock_request_helper, RequestSSE(_, _, _, _, _, _, _, _))
      .WillOnce([&](const std::string& method, const GURL& url,
                    const std::string& body, const std::string& content_type,
                    DataReceivedCallback data_received_callback,
                    ResultCallback result_callback,
                    const base::flat_map<std::string, std::string>& headers,
                    const api_request_helper::APIRequestOptions& options) {
        // Simulate completion
        auto completion_dict = base::test::ParseJsonDict(R"({
          "object": "chat.completion.chunk",
          "model": "automatic",
          "choices": [{
            "delta": {"content": "Verified response"}
          }]
        })");
        data_received_callback.Run(
            base::ok(base::Value(std::move(completion_dict))));

        base::flat_map<std::string, std::string> response_headers;
        response_headers[kBraveNearVerifiedHeader] = "true";
        std::move(result_callback)
            .Run(api_request_helper::APIRequestResult(200, {}, response_headers,
                                                      net::OK, GURL()));
        run_loop.Quit();
        return Ticket();
      });

  EXPECT_CALL(mock_callbacks, OnDataReceived(_))
      .WillOnce([&](EngineConsumer::GenerationResultData result) {
        ASSERT_TRUE(result.event);
        EXPECT_TRUE(result.event->is_completion_event());
        EXPECT_EQ(result.event->get_completion_event()->completion,
                  expected_completion_response);
        EXPECT_FALSE(result.is_near_verified);
      });

  EXPECT_CALL(mock_callbacks, OnCompleted(_))
      .WillOnce([](EngineConsumer::GenerationResult result) {
        ASSERT_TRUE(result.has_value());
        EXPECT_THAT(result->is_near_verified, testing::Optional(true));
      });

  client_->PerformRequest(
      std::move(messages), std::nullopt, /* oai_tool_definitions */
      std::nullopt,                      /* preferred_tool_name */
      {mojom::ConversationCapability::CONTENT_AGENT},
      base::BindRepeating(&MockCallbacks::OnDataReceived,
                          base::Unretained(&mock_callbacks)),
      base::BindOnce(&MockCallbacks::OnCompleted,
                     base::Unretained(&mock_callbacks)));

  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(client_.get());
  testing::Mock::VerifyAndClearExpectations(mock_request_helper);
}

TEST_F(ConversationAPIClientUnitTest, PerformRequest_FailWithEmptyMessages) {
  // Tests handling invalid request parameters (empty messages)
  std::vector<OAIMessage> messages;

  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::StrictMock<MockCallbacks> mock_callbacks;

  // Intercept API Request Helper call and verify the request is not made
  EXPECT_CALL(*mock_request_helper, RequestSSE(_, _, _, _, _, _, _, _))
      .Times(0);

  // Callbacks should be passed through and translated from APIRequestHelper
  // format.
  EXPECT_CALL(mock_callbacks, OnDataReceived).Times(0);
  EXPECT_CALL(
      mock_callbacks,
      OnCompleted(testing::Eq(base::unexpected(mojom::APIError::None))));

  // Begin request with empty messages
  client_->PerformRequest(
      std::move(messages), std::nullopt, /* oai_tool_definitions */
      std::nullopt,                      /* preferred_tool_name */
      {},
      base::BindRepeating(&MockCallbacks::OnDataReceived,
                          base::Unretained(&mock_callbacks)),
      base::BindOnce(&MockCallbacks::OnCompleted,
                     base::Unretained(&mock_callbacks)));

  testing::Mock::VerifyAndClearExpectations(client_.get());
  testing::Mock::VerifyAndClearExpectations(mock_request_helper);
  testing::Mock::VerifyAndClearExpectations(credential_manager_.get());
}

TEST_F(ConversationAPIClientUnitTest, PerformRequest_NullEventUponBadResponse) {
  // Tests handling of successful response with invalid/unparseable body
  auto messages = GetMockMessagesAndExpectedMessagesJson().first;

  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::StrictMock<MockCallbacks> mock_callbacks;
  base::RunLoop run_loop;

  EXPECT_CALL(*mock_request_helper, Request(_, _, _, _, _, _, _, _))
      .WillOnce(
          [&](const std::string& method, const GURL& url,
              const std::string& body, const std::string& content_type,
              ResultCallback result_callback,
              const base::flat_map<std::string, std::string>& headers,
              const api_request_helper::APIRequestOptions& options,
              api_request_helper::APIRequestHelper::ResponseConversionCallback
                  conversion_callback) {
            // Simulate successful response with invalid/unparseable body
            auto invalid_response = base::test::ParseJsonDict(R"({
          "invalid_field": "no choices array"
        })");
            std::move(result_callback)
                .Run(api_request_helper::APIRequestResult(
                    200, base::Value(std::move(invalid_response)), {}, net::OK,
                    GURL()));

            run_loop.Quit();
            return Ticket();
          });

  // When parsing fails, should return null event
  EXPECT_CALL(mock_callbacks, OnCompleted(_))
      .WillOnce([&](const EngineConsumer::GenerationResult& result) {
        ASSERT_TRUE(result.has_value());
        EXPECT_EQ(result.value(),
                  EngineConsumer::GenerationResultData(nullptr, std::nullopt));
      });

  client_->PerformRequest(std::move(messages),
                          std::nullopt, /* oai_tool_definitions */
                          std::nullopt, /* preferred_tool_name */
                          {}, base::NullCallback(),
                          base::BindOnce(&MockCallbacks::OnCompleted,
                                         base::Unretained(&mock_callbacks)));

  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(client_.get());
  testing::Mock::VerifyAndClearExpectations(mock_request_helper);
  testing::Mock::VerifyAndClearExpectations(credential_manager_.get());
}

TEST_F(ConversationAPIClientUnitTest, PerformRequest_ServerErrorResponse) {
  // Tests handling of server error response (rate limit)
  auto messages = GetMockMessagesAndExpectedMessagesJson().first;

  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::StrictMock<MockCallbacks> mock_callbacks;
  base::RunLoop run_loop;

  EXPECT_CALL(*mock_request_helper, Request(_, _, _, _, _, _, _, _))
      .WillOnce(
          [&](const std::string& method, const GURL& url,
              const std::string& body, const std::string& content_type,
              ResultCallback result_callback,
              const base::flat_map<std::string, std::string>& headers,
              const api_request_helper::APIRequestOptions& options,
              api_request_helper::APIRequestHelper::ResponseConversionCallback
                  conversion_callback) {
            // Simulate rate limit error (429)
            std::move(result_callback)
                .Run(api_request_helper::APIRequestResult(
                    net::HTTP_TOO_MANY_REQUESTS, base::Value(), {}, net::OK,
                    GURL()));

            run_loop.Quit();
            return Ticket();
          });

  // Should return RateLimitReached error
  EXPECT_CALL(mock_callbacks, OnCompleted(_))
      .WillOnce([&](const EngineConsumer::GenerationResult& result) {
        ASSERT_FALSE(result.has_value());
        EXPECT_EQ(result.error(), mojom::APIError::RateLimitReached);
      });

  client_->PerformRequest(std::move(messages),
                          std::nullopt, /* oai_tool_definitions */
                          std::nullopt, /* preferred_tool_name */
                          {}, base::NullCallback(),
                          base::BindOnce(&MockCallbacks::OnCompleted,
                                         base::Unretained(&mock_callbacks)));

  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(client_.get());
  testing::Mock::VerifyAndClearExpectations(mock_request_helper);
  testing::Mock::VerifyAndClearExpectations(credential_manager_.get());
}

// A response over the size limit keeps its HTTP status, and fails with an error
// that isn't retried. The server accepted the request, so its credential isn't
// put back.
TEST_F(ConversationAPIClientUnitTest, PerformRequest_StreamOverSizeLimitFails) {
  credential_ =
      CredentialCacheEntry{"credential", base::Time::Now() + base::Hours(1)};
  EXPECT_CALL(*credential_manager_, PutCredentialInCache(_)).Times(0);
  EXPECT_CALL(*client_->GetMockAPIRequestHelper(),
              RequestSSE(_, _, _, _, _, _, _, _))
      .WillOnce([](const std::string& method, const GURL& url,
                   const std::string& body, const std::string& content_type,
                   DataReceivedCallback data_received_callback,
                   ResultCallback result_callback,
                   const base::flat_map<std::string, std::string>& headers,
                   const api_request_helper::APIRequestOptions& options) {
        EXPECT_EQ(options.max_body_size, kMaxStreamedResponseBytes);
        std::move(result_callback)
            .Run(api_request_helper::APIRequestResult(
                net::HTTP_OK, base::Value(), {},
                net::ERR_INSUFFICIENT_RESOURCES, GURL()));
        return Ticket();
      });

  base::test::TestFuture<EngineConsumer::GenerationResult> future;
  // With a data callback, the response is streamed.
  client_->PerformRequest(GetMockMessagesAndExpectedMessagesJson().first,
                          std::nullopt, /* oai_tool_definitions */
                          std::nullopt, /* preferred_tool_name */
                          {}, base::DoNothing(), future.GetCallback());

  EngineConsumer::GenerationResult result = future.Take();
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error(), mojom::APIError::InternalError);
  ASSERT_TRUE(result.error().details);
  EXPECT_EQ(result.error().details->status_code,
            net::ERR_INSUFFICIENT_RESOURCES);
}

TEST_F(ConversationAPIClientUnitTest, OnQueryDataReceived_ContentReceipt) {
  // Test content receipt event parsing in OnQueryDataReceived
  testing::StrictMock<MockCallbacks> mock_callbacks;

  // Case 1: Normal case with both total_tokens and trimmed_tokens present
  {
    SCOPED_TRACE("Both total_tokens and trimmed_tokens present");
    auto content_receipt = base::test::ParseJsonDict(R"({
      "object": "brave-chat.contentReceipt",
      "model": "automatic",
      "total_tokens": 1234567890,
      "trimmed_tokens": 987654321
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_content_receipt_event());
          EXPECT_EQ(result.event->get_content_receipt_event()->total_tokens,
                    1234567890u);
          EXPECT_EQ(result.event->get_content_receipt_event()->trimmed_tokens,
                    987654321u);
          EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(content_receipt))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 2: Both values missing (should default to 0)
  {
    SCOPED_TRACE("Both total_tokens and trimmed_tokens missing");
    auto content_receipt = base::test::ParseJsonDict(R"({
      "object": "brave-chat.contentReceipt",
      "model": "automatic"
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_content_receipt_event());
          EXPECT_EQ(result.event->get_content_receipt_event()->total_tokens,
                    0u);
          EXPECT_EQ(result.event->get_content_receipt_event()->trimmed_tokens,
                    0u);
          EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(content_receipt))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 3: Only total_tokens present
  {
    SCOPED_TRACE("Only total_tokens present");
    auto content_receipt = base::test::ParseJsonDict(R"({
      "object": "brave-chat.contentReceipt",
      "model": "automatic",
      "total_tokens": 5000
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_content_receipt_event());
          EXPECT_EQ(result.event->get_content_receipt_event()->total_tokens,
                    5000u);
          EXPECT_EQ(result.event->get_content_receipt_event()->trimmed_tokens,
                    0u);
          EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(content_receipt))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 4: Only trimmed_tokens present
  {
    SCOPED_TRACE("Only trimmed_tokens present");
    auto content_receipt = base::test::ParseJsonDict(R"({
      "object": "brave-chat.contentReceipt",
      "model": "automatic",
      "trimmed_tokens": 3000
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_content_receipt_event());
          EXPECT_EQ(result.event->get_content_receipt_event()->total_tokens,
                    0u);
          EXPECT_EQ(result.event->get_content_receipt_event()->trimmed_tokens,
                    3000u);
          EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(content_receipt))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 5: Negative values (should default to 0)
  {
    SCOPED_TRACE("Negative values default to 0");
    auto content_receipt = base::test::ParseJsonDict(R"({
      "object": "brave-chat.contentReceipt",
      "model": "automatic",
      "total_tokens": -100,
      "trimmed_tokens": -50
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_content_receipt_event());
          EXPECT_EQ(result.event->get_content_receipt_event()->total_tokens,
                    0u);
          EXPECT_EQ(result.event->get_content_receipt_event()->trimmed_tokens,
                    0u);
          EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(content_receipt))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 6: Mixed values (one positive, one negative)
  {
    SCOPED_TRACE("Mixed values - positive total, negative trimmed");
    auto content_receipt = base::test::ParseJsonDict(R"({
      "object": "brave-chat.contentReceipt",
      "model": "automatic",
      "total_tokens": 8000,
      "trimmed_tokens": -200
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_content_receipt_event());
          EXPECT_EQ(result.event->get_content_receipt_event()->total_tokens,
                    8000u);
          EXPECT_EQ(result.event->get_content_receipt_event()->trimmed_tokens,
                    0u);
          EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(content_receipt))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }
}

TEST_F(ConversationAPIClientUnitTest, OnQueryDataReceived_ToolStart) {
  // Test toolStart event parsing for server-side search tools
  testing::StrictMock<MockCallbacks> mock_callbacks;

  // Case 1: brave_web_search tool should emit SearchStatusEvent
  {
    SCOPED_TRACE("brave_web_search should emit SearchStatusEvent");
    auto tool_start = base::test::ParseJsonDict(R"({
      "object": "brave-chat.toolStart",
      "tool_name": "brave_web_search"
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_search_status_event());
          EXPECT_TRUE(result.event->get_search_status_event()->is_searching);
          EXPECT_FALSE(result.model_key.has_value());
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(tool_start))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 2: brave_news_search tool should emit SearchStatusEvent
  {
    SCOPED_TRACE("brave_news_search should emit SearchStatusEvent");
    auto tool_start = base::test::ParseJsonDict(R"({
      "object": "brave-chat.toolStart",
      "tool_name": "brave_news_search"
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_search_status_event());
          EXPECT_TRUE(result.event->get_search_status_event()->is_searching);
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(tool_start))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 3: Non-search tool should NOT emit SearchStatusEvent
  {
    SCOPED_TRACE("page_summary should not emit SearchStatusEvent");
    auto tool_start = base::test::ParseJsonDict(R"({
      "object": "brave-chat.toolStart",
      "tool_name": "page_summary"
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_)).Times(0);

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(tool_start))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 4: Empty tool_name should NOT emit SearchStatusEvent
  {
    SCOPED_TRACE("Empty tool_name should not emit SearchStatusEvent");
    auto tool_start = base::test::ParseJsonDict(R"({
      "object": "brave-chat.toolStart",
      "tool_name": ""
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_)).Times(0);

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(tool_start))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 5: Missing tool_name should NOT emit SearchStatusEvent
  {
    SCOPED_TRACE("Missing tool_name should not emit SearchStatusEvent");
    auto tool_start = base::test::ParseJsonDict(R"({
      "object": "brave-chat.toolStart"
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_)).Times(0);

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(tool_start))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }
}

TEST_F(ConversationAPIClientUnitTest, OnQueryDataReceived_InlineSearch) {
  // Test inline search event parsing in OnQueryDataReceived
  testing::StrictMock<MockCallbacks> mock_callbacks;

  // Case 1: Both query and results present - should emit InlineSearchEvent
  {
    SCOPED_TRACE("Both query and results present");
    auto inline_search = base::test::ParseJsonDict(R"({
      "object": "brave-chat.inlineSearch",
      "model": "automatic",
      "query": "weather today",
      "results": [
        {"title": "Weather.com", "url": "https://weather.com"},
        {"title": "AccuWeather", "url": "https://accuweather.com"}
      ]
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_inline_search_event());
          const auto* event = result.event->get_inline_search_event().get();
          EXPECT_EQ(event->query, "weather today");
          EXPECT_FALSE(event->results_json.empty());
          EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(inline_search))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 2: Missing query - no event should be emitted
  {
    SCOPED_TRACE("Missing query should not emit event");
    auto inline_search = base::test::ParseJsonDict(R"({
      "object": "brave-chat.inlineSearch",
      "results": [{"title": "Weather.com", "url": "https://weather.com"}]
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_)).Times(0);

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(inline_search))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 3: Missing results - no event should be emitted
  {
    SCOPED_TRACE("Missing results should not emit event");
    auto inline_search = base::test::ParseJsonDict(R"({
      "object": "brave-chat.inlineSearch",
      "query": "weather today"
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_)).Times(0);

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(inline_search))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 4: Empty results list - event should still be emitted
  {
    SCOPED_TRACE("Empty results list still emits event");
    auto inline_search = base::test::ParseJsonDict(R"({
      "object": "brave-chat.inlineSearch",
      "query": "nothing found",
      "results": []
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_inline_search_event());
          const auto* event = result.event->get_inline_search_event().get();
          EXPECT_EQ(event->query, "nothing found");
          EXPECT_FALSE(result.model_key.has_value());
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(inline_search))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 5: Empty query - no event should be emitted
  {
    SCOPED_TRACE("Missing query should not emit event");
    auto inline_search = base::test::ParseJsonDict(R"({
      "object": "brave-chat.inlineSearch",
      "query": "",
      "results": [{"title": "Weather.com", "url": "https://weather.com"}]
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_)).Times(0);

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(inline_search))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }
}

TEST_F(ConversationAPIClientUnitTest, OnQueryDataReceived_CompletionChunk) {
  // Test streaming completion chunk parsing in OnQueryDataReceived
  testing::StrictMock<MockCallbacks> mock_callbacks;

  // Case 1: Normal chat.completion.chunk with delta content
  {
    SCOPED_TRACE("Normal chunk with delta content");
    auto chunk = base::test::ParseJsonDict(R"({
      "id": "chatcmpl-123",
      "object": "chat.completion.chunk",
      "created": 1677652288,
      "model": "automatic",
      "choices": [{
        "index": 0,
        "delta": {
          "role": "assistant",
          "content": "This is a chunk."
        },
        "finish_reason": null
      }]
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_completion_event());
          EXPECT_EQ(result.event->get_completion_event()->completion,
                    "This is a chunk.");
          EXPECT_EQ(result.model_key, kChatAutomaticModelKey);
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(chunk))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 2: Chunk with empty content (should not call callback)
  {
    SCOPED_TRACE("Chunk with empty content - no callback");
    auto chunk = base::test::ParseJsonDict(R"({
      "id": "chatcmpl-456",
      "object": "chat.completion.chunk",
      "created": 1677652288,
      "model": "automatic",
      "choices": [{
        "index": 0,
        "delta": {
          "content": ""
        },
        "finish_reason": null
      }]
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_)).Times(0);

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(chunk))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 3: Chunk without model (model_key should be nullopt)
  {
    SCOPED_TRACE("Chunk without model field");
    auto chunk = base::test::ParseJsonDict(R"({
      "id": "chatcmpl-789",
      "object": "chat.completion.chunk",
      "created": 1677652288,
      "choices": [{
        "index": 0,
        "delta": {
          "content": "Chunk without model."
        },
        "finish_reason": null
      }]
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_completion_event());
          EXPECT_EQ(result.event->get_completion_event()->completion,
                    "Chunk without model.");
          EXPECT_FALSE(result.model_key.has_value());
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(chunk))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }

  // Case 4: Chunk with unknown model name (model_key should be nullopt)
  {
    SCOPED_TRACE("Chunk with unknown model name");
    auto chunk = base::test::ParseJsonDict(R"({
      "id": "chatcmpl-999",
      "object": "chat.completion.chunk",
      "created": 1677652288,
      "model": "unknown-model-name",
      "choices": [{
        "index": 0,
        "delta": {
          "content": "Chunk with unknown model."
        },
        "finish_reason": null
      }]
    })");

    EXPECT_CALL(mock_callbacks, OnDataReceived(_))
        .WillOnce([&](EngineConsumer::GenerationResultData result) {
          ASSERT_TRUE(result.event);
          ASSERT_TRUE(result.event->is_completion_event());
          EXPECT_EQ(result.event->get_completion_event()->completion,
                    "Chunk with unknown model.");
          EXPECT_FALSE(result.model_key.has_value());
        });

    client_->OnQueryDataReceived(
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::ok(base::Value(std::move(chunk))));

    testing::Mock::VerifyAndClearExpectations(&mock_callbacks);
  }
}

TEST_F(ConversationAPIClientUnitTest, ErrorParsing_SSE) {
  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  testing::StrictMock<MockCallbacks> mock_callbacks;
  base::RunLoop run_loop;
  int request_count = 0;
  int completed_count = 0;

  EXPECT_CALL(*mock_request_helper, RequestSSE(_, _, _, _, _, _, _, _))
      .Times(2)
      .WillRepeatedly(
          [&](const std::string& method, const GURL& url,
              const std::string& body, const std::string& content_type,
              DataReceivedCallback data_received_callback,
              ResultCallback result_callback,
              const base::flat_map<std::string, std::string>& headers,
              const api_request_helper::APIRequestOptions& options) {
            // Error body arrives via value_body() in the terminal
            // APIRequestResult, populated by APIRequestHelper from the non-2xx
            // SSE response body. First request hits the general rate limit,
            // second hits the model-specific one.
            auto error_dict = base::test::ParseJsonDict(
                request_count++ == 0
                    ? R"({"error":{"type":"1234","message":"rate limited"}})"
                    : R"({"error":{"type":"42904","message":"rate limited",)"
                      R"("rate_limit_expires_at":"2026-10-02T15:45:00Z"}})");
            std::move(result_callback)
                .Run(api_request_helper::APIRequestResult(
                    net::HTTP_TOO_MANY_REQUESTS,
                    base::Value(std::move(error_dict)), {}, net::OK, GURL()));
            return Ticket();
          });

  EXPECT_CALL(mock_callbacks, OnCompleted(_))
      .Times(2)
      .WillRepeatedly([&](EngineConsumer::GenerationResult result) {
        ASSERT_FALSE(result.has_value());
        ASSERT_TRUE(result.error().details);
        EXPECT_EQ(result.error().details->status_code,
                  net::HTTP_TOO_MANY_REQUESTS);
        if (completed_count++ == 0) {
          EXPECT_EQ(result.error().api_error,
                    mojom::APIError::RateLimitReached);
          EXPECT_EQ(result.error().details->error_type, "1234");
          EXPECT_EQ(result.error().details->rate_limit_expires_at,
                    std::nullopt);
          return;
        }
        EXPECT_EQ(result.error().api_error,
                  mojom::APIError::ModelRateLimitReached);
        EXPECT_EQ(result.error().details->error_type, "42904");
        base::Time expected_expires_at;
        ASSERT_TRUE(base::Time::FromUTCString("2026-10-02T15:45:00Z",
                                              &expected_expires_at));
        EXPECT_EQ(result.error().details->rate_limit_expires_at,
                  expected_expires_at);
        run_loop.Quit();
      });

  for (int i = 0; i < 2; ++i) {
    client_->PerformRequest(
        GetMockMessagesAndExpectedMessagesJson().first, std::nullopt,
        std::nullopt, {},
        base::BindRepeating(&MockCallbacks::OnDataReceived,
                            base::Unretained(&mock_callbacks)),
        base::BindOnce(&MockCallbacks::OnCompleted,
                       base::Unretained(&mock_callbacks)));
  }

  run_loop.Run();
}

TEST_F(ConversationAPIClientUnitTest, ErrorParsing_NonSSE) {
  MockAPIRequestHelper* mock_request_helper =
      client_->GetMockAPIRequestHelper();
  base::test::TestFuture<EngineConsumer::GenerationResult> future;

  EXPECT_CALL(*mock_request_helper, Request(_, _, _, _, _, _, _, _))
      .WillOnce(
          [&](const std::string& method, const GURL& url,
              const std::string& body, const std::string& content_type,
              ResultCallback result_callback,
              const base::flat_map<std::string, std::string>& headers,
              const api_request_helper::APIRequestOptions& options,
              api_request_helper::APIRequestHelper::ResponseConversionCallback
                  conversion_callback) {
            auto error_dict = base::test::ParseJsonDict(
                R"({"error":{"type":"5678","message":"rate limited"}})");
            std::move(result_callback)
                .Run(api_request_helper::APIRequestResult(
                    429, base::Value(std::move(error_dict)), {}, net::OK,
                    GURL()));
            return Ticket();
          });

  client_->PerformRequest(GetMockMessagesAndExpectedMessagesJson().first,
                          std::nullopt, std::nullopt, {}, base::NullCallback(),
                          future.GetCallback());

  auto result = future.Take();
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error().api_error, mojom::APIError::RateLimitReached);
  ASSERT_TRUE(result.error().details);
  EXPECT_EQ(result.error().details->status_code, 429);
  EXPECT_EQ(result.error().details->error_type, "5678");
}

}  // namespace ai_chat
