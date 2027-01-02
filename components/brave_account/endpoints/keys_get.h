/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_ENDPOINTS_KEYS_GET_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_ENDPOINTS_KEYS_GET_H_

#include "brave/components/brave_account/endpoints/error_body.h"
#include "brave/components/brave_account/endpoints/keys_get_bodies.h"
#include "brave/components/endpoint_client/brave_endpoint.h"
#include "brave/components/endpoint_client/request_types.h"
#include "brave/components/endpoint_client/response.h"

namespace brave_account::endpoints {

using KeysGet = endpoint_client::BraveEndpoint<
    "accounts.bsg",
    "/v2/keys",
    endpoint_client::Get,
    endpoint_client::Response<KeysGetSuccessBody, ErrorBody>>;

}  // namespace brave_account::endpoints

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_ENDPOINTS_KEYS_GET_H_
