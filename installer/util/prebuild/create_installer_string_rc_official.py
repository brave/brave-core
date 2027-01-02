# Copyright (c) 2023 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/. */

import pathlib
import sys

# __file__ is //base/i18n/win/embedded_i18n/create_string_rc.py (via exec()).
sys.path.append(
    str(pathlib.Path(__file__).resolve().parents[4] / 'brave/script')
)

from brave_chromium_utils import inline_file

inline_file(
    "//brave/installer/util/prebuild/create_installer_string_rc.py",
    globals(),
    locals(),
)

MODE_SPECIFIC_STRINGS = {
    'IDS_APP_SHORTCUTS_SUBDIR_NAME': {
        'brave': [
            'IDS_APP_SHORTCUTS_SUBDIR_NAME',
            'IDS_APP_SHORTCUTS_SUBDIR_NAME_BETA',
            'IDS_APP_SHORTCUTS_SUBDIR_NAME_DEV',
            'IDS_APP_SHORTCUTS_SUBDIR_NAME_CANARY',
        ],
        'brave_origin': [
            'IDS_APP_SHORTCUTS_SUBDIR_NAME',
            'IDS_APP_SHORTCUTS_SUBDIR_NAME_BETA',
            'IDS_APP_SHORTCUTS_SUBDIR_NAME_DEV',
            'IDS_APP_SHORTCUTS_SUBDIR_NAME_CANARY',
        ],
    },
    'IDS_INBOUND_MDNS_RULE_DESCRIPTION': {
        'brave': [
            'IDS_INBOUND_MDNS_RULE_DESCRIPTION',
            'IDS_INBOUND_MDNS_RULE_DESCRIPTION_BETA',
            'IDS_INBOUND_MDNS_RULE_DESCRIPTION_DEV',
            'IDS_INBOUND_MDNS_RULE_DESCRIPTION_CANARY',
        ],
        'brave_origin': [
            'IDS_INBOUND_MDNS_RULE_DESCRIPTION',
            'IDS_INBOUND_MDNS_RULE_DESCRIPTION_BETA',
            'IDS_INBOUND_MDNS_RULE_DESCRIPTION_DEV',
            'IDS_INBOUND_MDNS_RULE_DESCRIPTION_CANARY',
        ],
    },
    'IDS_INBOUND_MDNS_RULE_NAME': {
        'brave': [
            'IDS_INBOUND_MDNS_RULE_NAME',
            'IDS_INBOUND_MDNS_RULE_NAME_BETA',
            'IDS_INBOUND_MDNS_RULE_NAME_DEV',
            'IDS_INBOUND_MDNS_RULE_NAME_CANARY',
        ],
        'brave_origin': [
            'IDS_INBOUND_MDNS_RULE_NAME',
            'IDS_INBOUND_MDNS_RULE_NAME_BETA',
            'IDS_INBOUND_MDNS_RULE_NAME_DEV',
            'IDS_INBOUND_MDNS_RULE_NAME_CANARY',
        ],
    },
    'IDS_PRODUCT_NAME': {
        'brave': [
            'IDS_PRODUCT_NAME',
            'IDS_SHORTCUT_NAME_BETA',
            'IDS_SHORTCUT_NAME_DEV',
            'IDS_SXS_SHORTCUT_NAME',
        ],
        'brave_origin': [
            'IDS_PRODUCT_NAME',
            'IDS_SHORTCUT_NAME_BETA',
            'IDS_SHORTCUT_NAME_DEV',
            'IDS_SXS_SHORTCUT_NAME',
        ],
    },
}
