/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/endpoints/keys_get.h"

#include <optional>

#include "base/no_destructor.h"
#include "base/types/expected.h"
#include "brave/components/brave_account/endpoints/endpoint_test.h"
#include "net/base/net_errors.h"
#include "net/http/http_status_code.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_account::endpoints {

namespace {

using KeysGetTestCase = EndpointTestCase<KeysGet>;

const KeysGetTestCase* Success() {
  static const base::NoDestructor<KeysGetTestCase> kSuccess(
      {.test_name = "success",
       .http_status_code = net::HTTP_OK,
       .raw_response_body =
           R"({ "keyMaterial": "8e1fa0c5d2b7",
                "keyName": "wrapping",
                "serialNumber": 1,
                "service": "accounts",
                "updatedAt": "2026-12-10T12:00:00Z" })",
       .expected_response = {
           .net_error = net::OK, .status_code = net::HTTP_OK, .body = [] {
             KeysGet::Response::SuccessBody body;
             body.key_material = "8e1fa0c5d2b7";
             return body;
           }()}});
  return kSuccess.get();
}

// clang-format off
// application/json errors:
// - HTTP 401:
//   - { "code": null, "error": "Unauthorized", "status": 401 }
// - HTTP 403:
//   - { "code": null, "error": "Forbidden", "status": 403 }
// - HTTP 404:
//   - { "code": 12001, "error": "key not found", "status": 404 }
// - HTTP 5XX:
//   - { "code": null, "error": "Internal Server Error", "status": <5xx> }
// clang-format on
const KeysGetTestCase* ApplicationJsonErrorCodeIsNull() {
  static const base::NoDestructor<KeysGetTestCase>
      kApplicationJsonErrorCodeIsNull(
          {.test_name = "application_json_error_code_is_null",
           .http_status_code = net::HTTP_UNAUTHORIZED,
           .raw_response_body =
               R"({ "code": null,
                    "error": "Unauthorized",
                    "status": 401 })",
           .expected_response = {.net_error = net::OK,
                                 .status_code = net::HTTP_UNAUTHORIZED,
                                 .body = base::unexpected([] {
                                   KeysGet::Response::ErrorBody body;
                                   body.code = base::Value();
                                   return body;
                                 }())}});
  return kApplicationJsonErrorCodeIsNull.get();
}

const KeysGetTestCase* ApplicationJsonErrorCodeIsNotNull() {
  static const base::NoDestructor<KeysGetTestCase>
      kApplicationJsonErrorCodeIsNotNull(
          {.test_name = "application_json_error_code_is_not_null",
           .http_status_code = net::HTTP_NOT_FOUND,
           .raw_response_body =
               R"({ "code": 12001,
                    "error": "key not found",
                    "status": 404 })",
           .expected_response = {.net_error = net::OK,
                                 .status_code = net::HTTP_NOT_FOUND,
                                 .body = base::unexpected([] {
                                   KeysGet::Response::ErrorBody body;
                                   body.code = base::Value(12001);
                                   return body;
                                 }())}});
  return kApplicationJsonErrorCodeIsNotNull.get();
}

// non-application/json errors:
// - HTTP 5XX:
//   - plain text errors returned by AWS/load balancer
const KeysGetTestCase* NonApplicationJsonError() {
  static const base::NoDestructor<KeysGetTestCase> kNonApplicationJsonError(
      {.test_name = "non_application_json_error",
       .http_status_code = net::HTTP_INTERNAL_SERVER_ERROR,
       .raw_response_body = "non-application/json error",
       .expected_response = {.net_error = net::OK,
                             .status_code = net::HTTP_INTERNAL_SERVER_ERROR,
                             .body = std::nullopt}});
  return kNonApplicationJsonError.get();
}

using KeysGetTest = EndpointTest<KeysGet>;

}  // namespace

TEST_P(KeysGetTest, HandlesReplies) {
  RunTestCase();
}

INSTANTIATE_TEST_SUITE_P(KeysGetTestCases,
                         KeysGetTest,
                         testing::Values(Success(),
                                         ApplicationJsonErrorCodeIsNull(),
                                         ApplicationJsonErrorCodeIsNotNull(),
                                         NonApplicationJsonError()),
                         KeysGetTest::kNameGenerator);

}  // namespace brave_account::endpoints
