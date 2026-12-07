# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Import the Settings bottom inset provider.
re.match(re.pattern(r"(package org.chromium.chrome.browser.autofill;)"), replace = "${1}\n\nimport org.chromium.chrome.browser.settings.BottomInsetViewProvider;")

# Let Autofill editors supply their bottom inset target.
re.match(re.pattern(r"(class AutofillEditorBase extends Fragment\s+implements )"), replace = "${1}BottomInsetViewProvider, ")

# Inset the whole Autofill editor so its footer clears system navigation.
#
# The editor uses a ScrollView rather than the preference RecyclerView
# that Settings insets by default.
java.type("AutofillEditorBase", prepend = """@Override
public View getBottomInsetView(View fragmentView) {
    return fragmentView;
}

""")
