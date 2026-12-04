/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_TOR_TEST_TOR_TEST_UTILS_H_
#define BRAVE_BROWSER_TOR_TEST_TOR_TEST_UTILS_H_

#include <string>

namespace tor::test {

// Copies the test data for the Tor component `component_id` into the user
// data directory, as if it had been downloaded.
void DownloadTorComponent(const std::string& component_id);

}  // namespace tor::test

#endif  // BRAVE_BROWSER_TOR_TEST_TOR_TEST_UTILS_H_
