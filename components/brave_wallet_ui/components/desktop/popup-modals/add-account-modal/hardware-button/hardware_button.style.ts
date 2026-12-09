// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import styled from 'styled-components'
import Icon from '@brave/nala/react/icon'
import * as nala from '@brave/nala/tokens/css/variables'

// Shared Styles
import { Text } from '../../../../shared/style'

export const Container = styled.button`
  display: flex;
  justify-content: flex-start;
  align-items: flex-start;
  padding: 24px;
  width: 100%;
  outline: none;
  border: none;
  background-color: transparent;
  cursor: pointer;
`

export const Description = styled(Text)`
  width: 90%;
`

export const ArrowIcon = styled(Icon).attrs({ name: 'arrow-right' })`
  --leo-icon-size: 24px;
  color: ${nala.color.icon.interactive};
`

export const Divider = styled.div`
  width: 100%;
  height: 1px;
  background: ${nala.color.divider.subtle};
`

export const ArrowIconWrapper = styled.div`
  --leo-icon-size: 18px;
  --leo-icon-color: ${nala.color.primitive.brands.rorange2};
  display: flex;
  align-items: center;
  justify-content: center;
  min-width: 28px;
  min-height: 28px;
  background-color: color-mix(
    in srgb,
    ${nala.color.primitive.brands.rorange2} 10%,
    transparent
  );
  border-radius: ${nala.radius.full};
`
