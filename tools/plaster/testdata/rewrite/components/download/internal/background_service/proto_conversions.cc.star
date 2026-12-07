# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.namespace(
    "download",
    cxx.function(
        "ProtoConversions::DownloadClientToProto",
        # Convert CUSTOM_LIST_SUBSCRIPTIONS to its proto value.
        cxx.switch(
            "client",
            add_case = snippet("""
                case DownloadClient::CUSTOM_LIST_SUBSCRIPTIONS:
                  return protodb::DownloadClient::CUSTOM_LIST_SUBSCRIPTIONS;
            """),
        ),
    ),
    cxx.function(
        "ProtoConversions::DownloadClientFromProto",
        # Convert CUSTOM_LIST_SUBSCRIPTIONS back from its proto value.
        cxx.switch(
            "client",
            add_case = snippet("""
                case protodb::DownloadClient::CUSTOM_LIST_SUBSCRIPTIONS:
                  return DownloadClient::CUSTOM_LIST_SUBSCRIPTIONS;
            """),
        ),
    ),
)
