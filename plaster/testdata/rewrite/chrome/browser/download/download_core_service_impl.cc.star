# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Construct the Brave download manager delegate. A factory is
# used so that chrome/browser/download does not have to include
# Brave headers, and therefore does not depend on Brave targets.
# The factory is declared in
# chromium_src/chrome/browser/download/download_core_service_impl.cc.
cxx.construction("ChromeDownloadManagerDelegate", factory = "CreateBraveDownloadManagerDelegate")
