// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'

export type EmailAliasesLayout = {
  // Show the "New alias" button next to the list title instead of below the
  // list.
  createButtonInHeader: boolean
}

export const EmailAliasesLayoutContext =
  React.createContext<EmailAliasesLayout>({ createButtonInHeader: false })
