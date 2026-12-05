# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Mark the class abstract so it can no longer be constructed directly.
#
# Part of Brave's Browser Lock feature: CustomTabIncognitoManager is
# patched to construct BraveIncognitoCustomTabSnapshotController instead,
# but that patch only covers today's one call site. Making the class
# abstract turns any future, unpatched call site into a build failure
# instead of a silent fallback to upstream's own (weaker) screenshot
# decision.
java.type("IncognitoCustomTabSnapshotController", add_modifiers = "abstract")
