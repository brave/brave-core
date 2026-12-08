// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import styled from 'styled-components'
import Icon from '@brave/nala/react/icon'
import * as nala from '@brave/nala/tokens/css/variables'

// Shared Styles
import { Column, Text, WalletButton } from '$wallet/components/shared/style'

export const BackingLink = styled(WalletButton)`
  background: none;
  border: none;
  padding: 8px 0 0;
  cursor: pointer;
`

export const BackingLinkText = styled(Text)`
  color: ${nala.color.text.interactive};
`

export const MethodButton = styled(WalletButton)`
  display: flex;
  flex-direction: row;
  align-items: center;
  justify-content: space-between;
  width: 100%;
  gap: 12px;
  padding: 16px;
  border: 1px solid ${nala.color.divider.subtle};
  border-radius: ${nala.radius.l};
  background-color: ${nala.color.container.background};
  box-shadow: 0 1px 3px color-mix(in srgb, ${nala.color.black} 8%, transparent);
  cursor: pointer;

  &:hover {
    background-color: ${nala.color.container.highlight};
  }
`

export const MethodIcon = styled(Column)`
  --leo-icon-size: 18px;
  --leo-icon-color: ${nala.color.white};
  width: 35px;
  height: 35px;
  flex-shrink: 0;
  border-radius: ${nala.radius.full};
  background-color: ${nala.color.text.primary};

  @media (prefers-color-scheme: dark) {
    --leo-icon-color: ${nala.color.black};
  }
`

export const Chevron = styled(Icon)`
  --leo-icon-size: 16px;
  --leo-icon-color: ${nala.color.icon.default};
  flex-shrink: 0;
`
