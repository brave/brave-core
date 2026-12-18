// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { EmailAliasesPromo } from '../email_aliases_promo'

export const Promo = () => {
  return (
    <EmailAliasesPromo
      onClose={() => {}}
      onGetStarted={() => {}}
    />
  )
}

export default {
  title: 'Email Aliases/EmailAliasesPromo',
  decorators: [
    (Story: any) => {
      return (
        <div style={{ width: '464px', margin: '0 auto' }}>
          <Story />
        </div>
      )
    },
  ],
}
