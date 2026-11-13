/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wayback_machine/brave_wayback_machine_utils.h"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/fixed_flat_set.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "brave/components/brave_wayback_machine/pref_names.h"
#include "brave/components/brave_wayback_machine/url_constants.h"
#include "components/prefs/pref_service.h"
#include "net/base/ip_address.h"
#include "net/base/url_util.h"
#include "net/http/http_status_code.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "url/gurl.h"
#include "url/url_util.h"

bool IsWaybackMachineEnabledFor(const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return false;
  }

  if (net::IsLocalhost(url)) {
    return false;
  }

  const std::string_view host = url.host();
  net::IPAddress ip_address;
  if (net::ParseURLHostnameToAddress(host, &ip_address)) {
    return ip_address.IsPubliclyRoutable();
  }

  const std::string_view normalized_host =
      base::TrimString(host, ".", base::TRIM_TRAILING);
  if (normalized_host.empty() ||
      normalized_host.find('.') == std::string_view::npos) {
    return false;
  }

  static constexpr std::array<std::string_view, 13> kDisallowedHostSuffixes = {
      ".local",   ".internal", ".home.arpa",   ".onion",    ".lan",
      ".corp",    ".home",     ".localdomain", ".intranet", ".test",
      ".invalid", ".example",  ".i2p",
  };
  if (normalized_host == "home.arpa" ||
      std::ranges::any_of(kDisallowedHostSuffixes,
                          [&](std::string_view suffix) {
                            return normalized_host.ends_with(suffix);
                          })) {
    return false;
  }

  // Disable on web.archive.org
  if (normalized_host == kWaybackHost) {
    return false;
  }

  return true;
}

bool IsWaybackMachineEnabled(PrefService* prefs) {
  return prefs->GetBoolean(kBraveWaybackMachineEnabled);
}

bool ShouldCheckWaybackMachine(int response_code) {
  static constexpr auto responses = base::MakeFixedFlatSet<int>({
      net::HTTP_NOT_FOUND,              // 404
      net::HTTP_REQUEST_TIMEOUT,        // 408
      net::HTTP_GONE,                   // 410
      451,                              // Unavailable For Legal Reasons
      net::HTTP_INTERNAL_SERVER_ERROR,  // 500
      net::HTTP_BAD_GATEWAY,            // 502,
      net::HTTP_SERVICE_UNAVAILABLE,    // 503,
      net::HTTP_GATEWAY_TIMEOUT,        // 504,
      509,                              // Bandwidth Limit Exceeded
      520,                              // Web Server Returned an Unknown Error
      521,                              // Web Server Is Down
      523,                              // Origin Is Unreachable
      524,                              // A Timeout Occurred
      525,                              // SSL Handshake Failed
      526                               // Invalid SSL Certificate
  });

  return responses.contains(response_code);
}

bool ShouldAutoCheckWaybackMachine(int response_code) {
  return response_code == net::HTTP_NOT_FOUND ||
         response_code == net::HTTP_GONE;
}

GURL FixupWaybackQueryURL(const GURL& url) {
  constexpr char kTimeStampKey[] = "timestamp";
  constexpr char kCallbackKey[] = "callback";

  // Get latest page always from wayback machine by deleting timestamp and
  // callback keys in query string.
  // To find encoded key, compares keys after decoding.
  std::vector<std::string> query_parts;
  std::string fragment;
  for (net::QueryIterator it(url); !it.IsAtEnd(); it.Advance()) {
    std::string key = std::string(it.GetKey());
    url::UrlEscapeDecoder<1024> canonOutput(
        key, url::DecodeUrlMode::kUtf8OrIsomorphic);
    const std::string decoded_key = base::UTF16ToUTF8(canonOutput.view());
    // Skip target keys.
    if (decoded_key == kTimeStampKey || decoded_key == kCallbackKey)
      continue;

    query_parts.push_back(
        absl::StrFormat("%s=%s", key, std::string(it.GetValue())));
  }

  std::string query = base::JoinString(query_parts, "&");

  GURL::Replacements replacements;
  replacements.SetQueryStr(query);
  return url.ReplaceComponents(replacements);
}
