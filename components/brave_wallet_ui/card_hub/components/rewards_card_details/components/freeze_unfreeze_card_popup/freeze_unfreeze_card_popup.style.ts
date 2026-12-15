// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as nala from '@brave/nala/tokens/css/variables'
import NalaDialog from '@brave/nala/react/dialog'
import styled from 'styled-components'

export const Dialog = styled(NalaDialog)`
  --leo-dialog-padding: ${nala.spacing.xl};
  --leo-dialog-width: 320px;
`
