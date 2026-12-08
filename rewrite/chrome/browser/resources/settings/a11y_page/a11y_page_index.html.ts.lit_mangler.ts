// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { mangle } from 'lit_mangler'

// Removes the Captions subpage view; the row that used to link to it is
// removed by the companion a11y_page.html.ts.lit_mangler.ts override. This
// only exists in the Linux `if expr` block of this file, so ?. is used
// instead of throwing should that block go away.
mangle((root) => {
  root.getElementById('captions')?.remove()
})
