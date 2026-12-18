// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import styled from 'styled-components'
import * as nala from '@brave/nala/tokens/css/variables'

// Shared Styles
import { WalletButton } from '$wallet/components/shared/style'

export const MenuButton = styled(WalletButton)`
  --leo-icon-color: ${nala.color.icon.default};
  --leo-icon-size: 18px;
  cursor: pointer;
  display: flex;
  flex-direction: row;
  justify-content: flex-start;
  align-items: center;
  background: none;
  border: none;
  width: 100%;
  gap: ${nala.spacing.l};
  padding: ${nala.spacing.l};
  border-radius: ${nala.radius.m};
  &:hover {
    background-color: ${nala.color.container.highlight};
  }
`
