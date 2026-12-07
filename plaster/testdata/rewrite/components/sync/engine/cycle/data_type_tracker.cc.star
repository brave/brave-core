# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.namespace(
    "syncer",
    cxx.namespace(
        cxx.ANONYMOUS,
        cxx.function(
            "GetDefaultLocalChangeNudgeDelay",
            cxx.switch(
                "data_type",
                # Group AI_CHAT_CONVERSATION with the medium-nudge-delay data types in
                # GetDefaultLocalChangeNudgeDelay. Anchored on the function and the return
                # outcome, so it does not depend on any sibling case key.
                cxx.case("AUTOFILL_ENTITY_SUPPRESSION", add_entries = "AI_CHAT_CONVERSATION"),
            ),
        ),
        cxx.function(
            "CanGetCommitsFromExtensions",
            cxx.switch(
                "data_type",
                # Group AI_CHAT_CONVERSATION with the data types that cannot get commits
                # from extensions in CanGetCommitsFromExtensions.
                cxx.case("AUTOFILL_ENTITY_SUPPRESSION", add_entries = "AI_CHAT_CONVERSATION"),
            ),
        ),
    ),
)
