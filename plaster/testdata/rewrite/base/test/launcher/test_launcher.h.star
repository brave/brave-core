# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# The chromium_src wrapper subclasses this as the Brave `TestLauncher`.
cxx.type("TestLauncher",
    # Brave overrides both.
    cxx.method("OnTestFinished", make_virtual = True),
    cxx.method("MaybeSaveSummaryAsJSON", make_virtual = True),
    # The hook the Brave subclass overrides; OnTestFinished routes recorded
    # results through it.
    cxx.section("protected",
        add_member = "virtual const TestResult& OnTestResult(const TestResult& result) = 0;"),
    rename = "TestLauncher_ChromiumImpl",
    friend = "class TestLauncher",
)
