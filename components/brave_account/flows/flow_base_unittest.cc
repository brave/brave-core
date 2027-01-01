/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/flows/flow_base.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/check_deref.h"
#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "brave/components/brave_account/brave_account_state_prefs.h"
#include "brave/components/brave_account/endpoints/error_body.h"
#include "brave/components/brave_account/mojom/get_service_token.mojom.h"
#include "brave/components/brave_account/prefs.h"
#include "brave/components/endpoint_client/json_test_endpoint_bodies.h"
#include "brave/components/endpoint_client/request_types.h"
#include "brave/components/endpoint_client/response.h"
#include "brave/components/endpoint_client/test_support.h"
#include "components/os_crypt/async/browser/test_utils.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "components/prefs/testing_pref_service.h"
#include "net/base/net_errors.h"
#include "net/http/http_status_code.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_account {

namespace {

struct TestEndpoint {
  using Request =
      endpoint_client::Post<endpoint_client::JSONNonEmptyRequestBody>;
  using Response = endpoint_client::Response<endpoint_client::JSONSuccessBody,
                                             endpoints::ErrorBody>;
  static GURL URL() { return GURL("https://example.com/api/query"); }
};

class TestFlow : public FlowBase {
 public:
  using FlowBase::FlowBase;
  using FlowBase::SendFlowOwnedRequest;

  using SuccessBody = TestEndpoint::Response::SuccessBody;

  static bool IsValidSuccessBody(const SuccessBody& success_body) {
    return !success_body.success.empty();
  }

  void OnResponse(base::OnceCallback<void(TestEndpoint::Response)> callback,
                  TestEndpoint::Response response) {
    std::move(callback).Run(std::move(response));
  }

  void OnSuccessBody(mojom::Authentication::GetServiceTokenCallback callback,
                     SuccessBody success_body) {
    std::move(callback).Run(
        mojom::GetServiceTokenResult::New(std::move(success_body.success)));
  }
};

class FlowBaseTest : public testing::Test {
 protected:
  void SetUp() override {
    prefs::RegisterPrefs(pref_service_.registry());
    account_state_prefs_ = std::make_unique<AccountStatePrefs>(pref_service_);
    encryptor_ = os_crypt_async::GetTestEncryptorForTesting();
    flow_ = std::make_unique<TestFlow>(
        *account_state_prefs_, test_url_loader_factory_.GetSafeWeakWrapper(),
        *encryptor_);
  }

  base::test::TaskEnvironment task_environment_;
  TestingPrefServiceSimple pref_service_;
  std::unique_ptr<AccountStatePrefs> account_state_prefs_;
  network::TestURLLoaderFactory test_url_loader_factory_;
  scoped_refptr<os_crypt_async::Encryptor> encryptor_;
  std::unique_ptr<TestFlow> flow_;
};

}  // namespace

// Happy path: the user callback fires with the response.
// Smoke test that the `.Then(RemoveRequestHandle)` continuation doesn't
// break delivery.
TEST_F(FlowBaseTest, FlowOwnedRequest_DeliversResponse) {
  endpoint_client::MockResponseFor<TestEndpoint>(test_url_loader_factory_,
                                                 TestEndpoint::Response{
                                                     .net_error = net::OK,
                                                 });
  base::test::TestFuture<TestEndpoint::Response> future;
  flow_->SendFlowOwnedRequest<TestEndpoint>(
      TestEndpoint::Request(), &TestFlow::OnResponse, future.GetCallback());
  EXPECT_TRUE(future.Wait());
}

// `~FlowBase` must cancel still-pending flow-owned requests:
// no response is registered, so the loader hangs until the flow is
// destroyed, and the user callback must never run.
TEST_F(FlowBaseTest, FlowOwnedRequest_DestructionCancelsPendingRequest) {
  base::test::TestFuture<TestEndpoint::Response> future;
  flow_->SendFlowOwnedRequest<TestEndpoint>(
      TestEndpoint::Request(), &TestFlow::OnResponse, future.GetCallback());
  flow_.reset();
  EXPECT_FALSE(future.IsReady());
}

namespace {

struct SuccessBodyTestCase {
  using MojoExpected = base::expected<mojom::GetServiceTokenResultPtr,
                                      mojom::GetServiceTokenErrorPtr>;

  std::string test_name;
  TestEndpoint::Response endpoint_response;
  MojoExpected mojo_expected;
};

TestFlow::SuccessBody SuccessBody(std::string success) {
  TestFlow::SuccessBody success_body;
  success_body.success = std::move(success);
  return success_body;
}

SuccessBodyTestCase::MojoExpected ServerError(
    int net_error_or_http_status,
    mojom::GetServiceTokenServerErrorCode error_code) {
  return base::unexpected(mojom::GetServiceTokenError::NewServerError(
      mojom::GetServiceTokenServerError::New(net_error_or_http_status,
                                             error_code)));
}

const SuccessBodyTestCase* SuccessBodyNetError() {
  static const base::NoDestructor<SuccessBodyTestCase> kTestCase({
      .test_name = "success_body_net_error",
      .endpoint_response = {.net_error = net::ERR_FAILED},
      .mojo_expected =
          ServerError(net::ERR_FAILED,
                      mojom::GetServiceTokenServerErrorCode::kInvalidResponse),
  });
  return kTestCase.get();
}

const SuccessBodyTestCase* SuccessBodyMissing() {
  static const base::NoDestructor<SuccessBodyTestCase> kTestCase({
      .test_name = "success_body_missing",
      .endpoint_response = {.net_error = net::OK,
                            .status_code = net::HTTP_OK,
                            .body = std::nullopt},
      .mojo_expected =
          ServerError(net::HTTP_OK,
                      mojom::GetServiceTokenServerErrorCode::kInvalidResponse),
  });
  return kTestCase.get();
}

const SuccessBodyTestCase* SuccessBodyServerError() {
  static const base::NoDestructor<SuccessBodyTestCase> kTestCase({
      .test_name = "success_body_server_error",
      .endpoint_response = {.net_error = net::OK,
                            .status_code = net::HTTP_BAD_REQUEST,
                            .body = base::unexpected([] {
                              endpoints::ErrorBody error_body;
                              error_body.code = base::Value();
                              return error_body;
                            }())},
      .mojo_expected = ServerError(
          net::HTTP_BAD_REQUEST, mojom::GetServiceTokenServerErrorCode::kNull),
  });
  return kTestCase.get();
}

const SuccessBodyTestCase* SuccessBodyRejected() {
  static const base::NoDestructor<SuccessBodyTestCase> kTestCase({
      .test_name = "success_body_rejected",
      .endpoint_response = {.net_error = net::OK,
                            .status_code = net::HTTP_OK,
                            .body = SuccessBody("")},
      .mojo_expected =
          ServerError(net::HTTP_OK,
                      mojom::GetServiceTokenServerErrorCode::kInvalidResponse),
  });
  return kTestCase.get();
}

const SuccessBodyTestCase* SuccessBodySuccess() {
  static const base::NoDestructor<SuccessBodyTestCase> kTestCase({
      .test_name = "success_body_success",
      .endpoint_response = {.net_error = net::OK,
                            .status_code = net::HTTP_OK,
                            .body = SuccessBody("ok")},
      .mojo_expected = mojom::GetServiceTokenResult::New("ok"),
  });
  return kTestCase.get();
}

class FlowBaseSuccessBodyTest
    : public FlowBaseTest,
      public testing::WithParamInterface<const SuccessBodyTestCase*> {
 public:
  static constexpr auto kNameGenerator = [](const auto& info) {
    return CHECK_DEREF(info.param).test_name;
  };
};

}  // namespace

TEST_P(FlowBaseSuccessBodyTest, RepliesOrCallsHandler) {
  const auto& test_case = CHECK_DEREF(GetParam());
  endpoint_client::MockResponseFor<TestEndpoint>(test_url_loader_factory_,
                                                 test_case.endpoint_response);
  base::test::TestFuture<SuccessBodyTestCase::MojoExpected> future;
  flow_->SendFlowOwnedRequest<TestEndpoint>(
      TestEndpoint::Request(), &TestFlow::OnSuccessBody, future.GetCallback());
  EXPECT_EQ(future.Take(), test_case.mojo_expected);
}

INSTANTIATE_TEST_SUITE_P(FlowBaseTests,
                         FlowBaseSuccessBodyTest,
                         testing::Values(SuccessBodyNetError(),
                                         SuccessBodyMissing(),
                                         SuccessBodyServerError(),
                                         SuccessBodyRejected(),
                                         SuccessBodySuccess()),
                         FlowBaseSuccessBodyTest::kNameGenerator);

}  // namespace brave_account
