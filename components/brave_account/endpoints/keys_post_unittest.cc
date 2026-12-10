/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/endpoints/keys_post.h"

#include <optional>

#include "base/no_destructor.h"
#include "base/types/expected.h"
#include "brave/components/brave_account/endpoints/endpoint_test.h"
#include "net/base/net_errors.h"
#include "net/http/http_status_code.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_account::endpoints {

namespace {

using KeysPostTestCase = EndpointTestCase<KeysPost>;

const KeysPostTestCase* Success() {
  static const base::NoDestructor<KeysPostTestCase> kSuccess(
      {.test_name = "success",
       .http_status_code = net::HTTP_NO_CONTENT,
       .raw_response_body = "",
       .expected_response = {.net_error = net::OK,
                             .status_code = net::HTTP_NO_CONTENT,
                             .body = std::nullopt}});
  return kSuccess.get();
}

// clang-format off
// application/json errors:
// - HTTP 400:
//   - { "code": null, "error": "Bad Request", "status": 400 }
// - HTTP 401:
//   - { "code": null, "error": "Unauthorized", "status": 401 }
// - HTTP 403:
//   - { "code": null, "error": "Forbidden", "status": 403 }
// - HTTP 5XX:
//   - { "code": null, "error": "Internal Server Error", "status": <5xx> }
// clang-format on
const KeysPostTestCase* ApplicationJsonErrorCodeIsNull() {
  static const base::NoDestructor<KeysPostTestCase>
      kApplicationJsonErrorCodeIsNull(
          {.test_name = "application_json_error_code_is_null",
           .http_status_code = net::HTTP_BAD_REQUEST,
           .raw_response_body =
               R"({ "code": null,
                    "error": "Bad Request",
                    "status": 400 })",
           .expected_response = {.net_error = net::OK,
                                 .status_code = net::HTTP_BAD_REQUEST,
                                 .body = base::unexpected([] {
                                   KeysPost::Response::ErrorBody body;
                                   body.code = base::Value();
                                   return body;
                                 }())}});
  return kApplicationJsonErrorCodeIsNull.get();
}

// non-application/json errors:
// - HTTP 5XX:
//   - plain text errors returned by AWS/load balancer
const KeysPostTestCase* NonApplicationJsonError() {
  static const base::NoDestructor<KeysPostTestCase> kNonApplicationJsonError(
      {.test_name = "non_application_json_error",
       .http_status_code = net::HTTP_INTERNAL_SERVER_ERROR,
       .raw_response_body = "non-application/json error",
       .expected_response = {.net_error = net::OK,
                             .status_code = net::HTTP_INTERNAL_SERVER_ERROR,
                             .body = std::nullopt}});
  return kNonApplicationJsonError.get();
}

using KeysPostTest = EndpointTest<KeysPost>;

}  // namespace

TEST_P(KeysPostTest, HandlesReplies) {
  RunTestCase();
}

INSTANTIATE_TEST_SUITE_P(KeysPostTestCases,
                         KeysPostTest,
                         testing::Values(Success(),
                                         ApplicationJsonErrorCodeIsNull(),
                                         NonApplicationJsonError()),
                         KeysPostTest::kNameGenerator);

}  // namespace brave_account::endpoints
