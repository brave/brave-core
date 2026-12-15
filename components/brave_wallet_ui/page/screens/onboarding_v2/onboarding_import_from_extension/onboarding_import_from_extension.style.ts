// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import styled from 'styled-components'
import * as nala from '@brave/nala/tokens/css/variables'

// Shared Styles
import { Button } from '../onboarding.style'

export const SecondaryButton = styled(Button)`
  --leo-button-color: ${nala.color.text.secondary};
`
