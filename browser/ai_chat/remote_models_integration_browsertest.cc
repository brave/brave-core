// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/synchronization/lock.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/thread_annotations.h"
#include "brave/browser/ai_chat/ai_chat_browsertest_util.h"
#include "brave/components/ai_chat/core/browser/model_service.h"
#include "brave/components/ai_chat/core/browser/remote_models_serialization.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "services/network/public/cpp/network_switches.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ai_chat {

namespace {

mojom::ModelPtr MakeServerTestModel(const std::string& key) {
  auto leo_opts = mojom::LeoModelOptions::New();
  leo_opts->name = key + "-model";
  leo_opts->display_maker = "Test Corp";
  leo_opts->description = "A test model";
  leo_opts->category = mojom::ModelCategory::CHAT;
  leo_opts->access = mojom::ModelAccess::BASIC;
  leo_opts->max_associated_content_length = 100000;
  leo_opts->long_conversation_warning_character_limit = 200000;

  auto model = mojom::Model::New();
  model->key = key;
  model->display_name = key + " Display";
  model->is_suggested_model = false;
  model->is_near_model = false;
  model->supported_capabilities = {};
  model->options = mojom::ModelOptions::NewLeoModelOptions(std::move(leo_opts));
  return model;
}

}  // namespace

// End-to-end coverage of the remote-models feature over a real network stack:
// an embedded HTTPS server stands in for the remote-models endpoint.
// `kAIChatRemoteModelsConfig` is enabled with a long cache TTL. These tests
// assert the first fetch and whether the refresh timer is running; they do
// not wait for that timer to fire.
class RemoteModelsIntegrationBrowserTest : public InProcessBrowserTest {
 public:
  RemoteModelsIntegrationBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {
    scoped_feature_list_.InitAndEnableFeatureWithParameters(
        features::kAIChatRemoteModelsConfig, {{"cache_ttl", "1h"}});
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");
    https_server_.RegisterRequestHandler(base::BindRepeating(
        &RemoteModelsIntegrationBrowserTest::HandleModelsRequest,
        base::Unretained(this)));
    https_server_.StartAcceptingConnections();

    // Side panel entry switches otherwise defer the outgoing entry's view
    // swap (and thus its WebContents-hidden signal) until the incoming
    // entry's content proxy reports ready, which is asynchronous.
    auto* side_panel_ui = SidePanelUI::From(browser());
    ASSERT_TRUE(side_panel_ui);
    side_panel_ui->SetNoDelaysForTesting(true);
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    ASSERT_TRUE(https_server_.InitializeAndListen());
    command_line->AppendSwitchASCII(
        network::switches::kHostResolverRules,
        "MAP * " + https_server_.host_port_pair().ToString() +
            ",EXCLUDE localhost");
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
  }

  // Sets the models the server responds with, or `std::nullopt` to make it
  // respond with an HTTP error. Thread-safe: the embedded server dispatches
  // request handlers on its own IO thread.
  void SetServerModels(std::optional<std::vector<mojom::ModelPtr>> models) {
    base::AutoLock lock(lock_);
    server_models_ = std::move(models);
  }

  int GetRequestCount() {
    base::AutoLock lock(lock_);
    return request_count_;
  }

  ModelService* GetModelService() {
    return GetModelServiceForBrowserTest(browser());
  }

  void ShowSidePanelEntry(SidePanelEntryId id) {
    SidePanelUI::From(browser())->Show(id);
  }

 private:
  std::unique_ptr<net::test_server::HttpResponse> HandleModelsRequest(
      const net::test_server::HttpRequest& request) {
    if (request.GetURL().path() != "/v1/models") {
      return nullptr;
    }

    base::AutoLock lock(lock_);
    ++request_count_;

    auto response = std::make_unique<net::test_server::BasicHttpResponse>();
    if (!server_models_) {
      response->set_code(net::HTTP_INTERNAL_SERVER_ERROR);
      return response;
    }
    response->set_code(net::HTTP_OK);
    response->set_content_type("application/json");
    response->set_content(
        base::WriteJson(SerializeModels(*server_models_)).value_or(""));
    return response;
  }

  net::test_server::EmbeddedTestServer https_server_;
  content::ContentMockCertVerifier mock_cert_verifier_;
  base::test::ScopedFeatureList scoped_feature_list_;

  base::Lock lock_;
  int request_count_ GUARDED_BY(lock_) = 0;
  std::optional<std::vector<mojom::ModelPtr>> server_models_ GUARDED_BY(lock_);
};

IN_PROC_BROWSER_TEST_F(RemoteModelsIntegrationBrowserTest,
                       NoFetchWhenLeoNeverOpened) {
  EXPECT_EQ(GetModelService()->GetRemoteModelsVisibleSurfaceCountForTesting(),
            0u);
  EXPECT_FALSE(
      GetModelService()->IsRemoteModelsRefreshTimerRunningForTesting());
}

IN_PROC_BROWSER_TEST_F(RemoteModelsIntegrationBrowserTest,
                       OpeningSidePanelFetchesRemoteModelsAndUpdatesList) {
  std::vector<mojom::ModelPtr> models;
  models.push_back(MakeServerTestModel("remote-test-model"));
  SetServerModels(std::move(models));

  ShowSidePanelEntry(SidePanelEntryId::kChatUI);

  ASSERT_TRUE(base::test::RunUntil(
      [&] { return GetModelService()->GetModel("remote-test-model"); }));
  EXPECT_EQ(GetRequestCount(), 1);
}

IN_PROC_BROWSER_TEST_F(RemoteModelsIntegrationBrowserTest,
                       FetchFailureFallsBackToHardcodedModels) {
  SetServerModels(std::nullopt);
  const size_t hardcoded_model_count = GetModelService()->GetModels().size();

  ShowSidePanelEntry(SidePanelEntryId::kChatUI);

  // Wait for the failed refresh to fully complete, not just for the server
  // to receive the request: a completed refresh (re)arms the timer whether
  // it succeeded or failed, so this is a real completion signal rather than
  // an arbitrary wait.
  ASSERT_TRUE(base::test::RunUntil([&] {
    return GetModelService()->IsRemoteModelsRefreshTimerRunningForTesting();
  }));

  // `kChatAutomaticModelKey` would be present even without this test
  // exercising anything, since it's a hardcoded model loaded synchronously
  // at construction. What the failed fetch must NOT do is disturb that
  // hardcoded list.
  EXPECT_EQ(GetRequestCount(), 1);
  EXPECT_EQ(GetModelService()->GetModels().size(), hardcoded_model_count);
  EXPECT_TRUE(GetModelService()->GetModel(kChatAutomaticModelKey));
}

IN_PROC_BROWSER_TEST_F(RemoteModelsIntegrationBrowserTest,
                       SwitchingAwayStopsFurtherRefreshes) {
  std::vector<mojom::ModelPtr> models;
  models.push_back(MakeServerTestModel("remote-test-model"));
  SetServerModels(std::move(models));

  ShowSidePanelEntry(SidePanelEntryId::kChatUI);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return GetModelService()->IsRemoteModelsRefreshTimerRunningForTesting();
  }));

  ShowSidePanelEntry(SidePanelEntryId::kBookmarks);

  // Hiding the last visible surface stops the timer. On Mac that hide is
  // delivered from the Cocoa view on a later turn
  // (`WebContentsViewMac::OnWindowVisibilityChanged`), so it is not visible
  // to a check in the same turn as `Show()`. Wait for the timer to stop.
  // That is still the hide signal, not a wait for the TTL.
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !GetModelService()->IsRemoteModelsRefreshTimerRunningForTesting();
  }));
  EXPECT_EQ(GetRequestCount(), 1);
}

IN_PROC_BROWSER_TEST_F(RemoteModelsIntegrationBrowserTest,
                       SwitchingBackWithinTTLDoesNotRefetch) {
  std::vector<mojom::ModelPtr> models;
  models.push_back(MakeServerTestModel("remote-test-model"));
  SetServerModels(std::move(models));

  ShowSidePanelEntry(SidePanelEntryId::kChatUI);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return GetModelService()->IsRemoteModelsRefreshTimerRunningForTesting();
  }));

  ShowSidePanelEntry(SidePanelEntryId::kBookmarks);
  // Mac delivers the hide on a later turn
  // (`WebContentsViewMac::OnWindowVisibilityChanged`).
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !GetModelService()->IsRemoteModelsRefreshTimerRunningForTesting();
  }));

  ShowSidePanelEntry(SidePanelEntryId::kChatUI);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return GetModelService()->IsRemoteModelsRefreshTimerRunningForTesting();
  }));
  EXPECT_EQ(GetRequestCount(), 1);
}

}  // namespace ai_chat
