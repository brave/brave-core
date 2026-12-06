# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "IncognitoTabbedSnapshotControllerTest",
    java.method(
        "before",
        # Construct via an empty anonymous subclass, since the class under test
        # is now abstract.
        #
        # Part of Brave's Browser Lock feature: see this class's own plaster for
        # why. The empty body changes nothing — these tests exercise upstream's
        # own decision logic, not Brave's override, so they must keep
        # constructing the base class rather than switch to our subclass.
        re.match(re.pattern(r"mIsIncognitoShowingSupplier\);"), replace = "mIsIncognitoShowingSupplier) {};"),
    ),
)
