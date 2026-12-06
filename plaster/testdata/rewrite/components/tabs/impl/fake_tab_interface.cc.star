# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.namespace(
    "tabs",
    cxx.function(
        "FakeTabInterface::UpdateProperties",
        # Handle TREE_NODE in FakeTabInterface::UpdateProperties().
        #
        # Like in TabModel::UpdateProperties(), a tree-tab node carries no
        # pinned/group/split state of its own. TREE_NODE only exists outside
        # Android, while this test support also builds on Android.
        re.match(re.pattern(r"(void FakeTabInterface::UpdateProperties\(\)\s*\{.*?switch \(ancestor->type\(\)\)\s*\{)", dotall = True), replace = "${1}\n#if BUILDFLAG(ENABLE_BRAVE_TREE_TABS)\n      case TabCollection::Type::TREE_NODE:\n        break;\n#endif  // BUILDFLAG(ENABLE_BRAVE_TREE_TABS)"),
    ),
)
