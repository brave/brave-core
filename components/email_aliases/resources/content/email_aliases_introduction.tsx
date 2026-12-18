// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { getLocale } from '$web-common/locale'
import { color, radius, spacing } from '@brave/nala/tokens/css/variables'
import * as React from 'react'
import Card from './styles/Card'
import SecureLink from '$web-common/SecureLink'
import styled from 'styled-components'
import './strings'

const SectionTitle = styled(Card)`
  border-radius: ${radius.m};
  padding: ${spacing['2Xl']} ${spacing['2Xl']} ${spacing.l} ${spacing['2Xl']};
  display: flex;
  flex-direction: column;
  row-gap: ${spacing.m};
`

const StyledLink = styled(SecureLink)`
  color: ${color.text.interactive};
`

export const Introduction = () => (
  <SectionTitle>
    <div>
      <h4>{getLocale(S.SETTINGS_EMAIL_ALIASES_SHORT_DESCRIPTION)}</h4>
    </div>
    <div>
      {getLocale(S.SETTINGS_EMAIL_ALIASES_DESCRIPTION)}{' '}
      <StyledLink
        href='https://support.brave.app/hc/en-us/articles/45530506862349'
        target='_blank'
        rel='noopener noreferrer'
      >
        {getLocale(S.SETTINGS_EMAIL_ALIASES_LEARN_MORE)}
      </StyledLink>
    </div>
  </SectionTitle>
)
