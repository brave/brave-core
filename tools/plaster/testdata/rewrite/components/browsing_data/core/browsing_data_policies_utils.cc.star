# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Account for Brave's extra UserSelectableType in the kLastType
# static_assert. Add one to the upstream count rather than matching its
# value, so the assert is undisturbed when upstream adds or removes types.
cxx.static_assert("syncer::UserSelectableType::kLastType", adjust = 1)
