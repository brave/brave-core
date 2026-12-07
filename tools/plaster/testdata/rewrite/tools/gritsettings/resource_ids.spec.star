# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Register brave_strings.grd and brave_origin_strings.grd.
py.dict_key("chrome/app/chromium_strings.grd", insert_after = [
    '"chrome/app/brave_strings.grd": {\n  "messages": [800],\n}',
    '"chrome/app/brave_origin_strings.grd": {\n  "messages": [800],\n}',
])

# Register components_brave_strings.grd and
# components_brave_origin_strings.grd.
py.dict_key("components/components_chromium_strings.grd", insert_after = [
    '"components/components_brave_strings.grd": {\n  "messages": [7020],\n}',
    '"components/components_brave_origin_strings.grd": {\n  "messages": [7020],\n}',
])

py.dict_key(
    "<(SHARED_INTERMEDIATE_DIR)/chrome/browser/resources/extensions/resources.grd",
    # Grow the reserved id range for extensions/resources.grd, since Brave
    # adds its own <include>s to it.
    py.dict_key("sizes", py.dict_key("includes", replace_element = {"120": "123"})),
)

py.dict_key(
    "<(SHARED_INTERMEDIATE_DIR)/chrome/browser/resources/history/resources.grd",
    # Grow the reserved id range for history/resources.grd, since Brave adds
    # its own <include>s to it.
    py.dict_key("sizes", py.dict_key("includes", replace_element = {"60": "63"})),
)

py.dict_key(
    "<(SHARED_INTERMEDIATE_DIR)/chrome/browser/resources/settings/resources.grd",
    # Grow the reserved id range for settings/resources.grd, since Brave adds
    # its own <include>s to it.
    py.dict_key("sizes", py.dict_key("includes", replace_element = {"800": "1060"})),
)

py.dict_key(
    "<(SHARED_INTERMEDIATE_DIR)/ui/webui/resources/webui_code_cache_resources.grd",
    # Grow the reserved id range for webui_code_cache_resources.grd, since
    # Brave adds its own <include>s to it.
    py.dict_key("sizes", py.dict_key("includes", replace_element = {"250": "252"})),
)

py.dict_key(
    "<(SHARED_INTERMEDIATE_DIR)/ui/webui/resources/webui_resources.grd",
    # Grow the reserved id range for webui_resources.grd, since Brave adds its
    # own <include>s to it.
    py.dict_key("sizes", py.dict_key("includes", replace_element = {"1100": "1410"})),
)
