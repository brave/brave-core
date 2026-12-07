# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.namespace(
    "download",
    cxx.function(
        "BackgroundDownloadClientToString",
        # Give CUSTOM_LIST_SUBSCRIPTIONS a display string.
        cxx.switch("client", add_case = snippet("""
            case DownloadClient::CUSTOM_LIST_SUBSCRIPTIONS:
              return "CustomListSubscriptions";
        """)),
    ),
)
