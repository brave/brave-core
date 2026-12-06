# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.namespace(
    "syncer",
    cxx.function(
        "SyncPrefs::GetPrefNameForType",
        # Return the kSyncAIChat pref for the kAIChat type, at the end of the switch
        # in GetPrefNameForType.
        cxx.switch("type", add_case = snippet("""
            case UserSelectableType::kAIChat:
              return prefs::internal::kSyncAIChat;
        """)),
    ),
    cxx.function(
        "SyncPrefs::IsTypeSupportedInTransportMode",
        # Mark kAIChat as supported in transport mode, at the end of the switch in
        # IsTypeSupportedInTransportMode.
        cxx.switch("type", add_case = snippet("""
            case UserSelectableType::kAIChat:
              return true;
        """)),
    ),
    cxx.function(
        "SyncPrefs::IsTypeSelectedByDefaultInTransportMode",
        # Mark kAIChat as selected by default in transport mode, at the end of the
        # switch in IsTypeSelectedByDefaultInTransportMode.
        cxx.switch("type", add_case = snippet("""
            case UserSelectableType::kAIChat:
              return true;
        """)),
    ),
)
