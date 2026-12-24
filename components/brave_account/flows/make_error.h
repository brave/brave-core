/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_MAKE_ERROR_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_MAKE_ERROR_H_

#include <utility>

#include "base/types/expected.h"
#include "brave/components/brave_account/endpoints/error_body.h"
#include "mojo/public/cpp/bindings/enum_utils.h"

namespace brave_account::internal {

template <typename Error>
using ClientErrorCodeOf =
    decltype(std::declval<Error>().get_client_error()->error_code);

template <typename Error>
using ServerErrorCodeOf =
    decltype(std::declval<Error>().get_server_error()->error_code);

template <typename Error>
auto MakeClientError(ClientErrorCodeOf<Error> code) {
  return base::unexpected(Error::NewClientError({std::in_place, code}));
}

template <typename Error>
auto MakeServerError(int net_error_or_http_status,
                     ServerErrorCodeOf<Error> code) {
  return base::unexpected(
      Error::NewServerError({std::in_place, net_error_or_http_status, code}));
}

template <typename Error>
auto ToServerError(int net_error_or_http_status,
                   const endpoints::ErrorBody& error_body) {
  using Code = ServerErrorCodeOf<Error>;

  auto code = Code::kUnknown;
  if (const auto value = error_body.code.GetIfInt()) {
    code = mojo::ConvertIntToMojoEnum<Code>(*value).value_or(Code::kUnknown);
  } else if (error_body.code.is_none()) {
    code = Code::kNull;
  }

  return Error::NewServerError({std::in_place, net_error_or_http_status, code});
}

}  // namespace brave_account::internal

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_MAKE_ERROR_H_
