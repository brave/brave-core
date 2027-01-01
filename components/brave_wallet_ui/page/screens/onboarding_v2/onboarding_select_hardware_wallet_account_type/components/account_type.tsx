// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Icon from '@brave/nala/react/icon'

// Style Components
import { Row, Column, Text } from '$wallet/components/shared/style'
import {
  Container,
  NetworkIcon,
  ArrowIconWrapper,
  NetworkIcons,
  Description,
} from './account_type.style'

interface Props {
  title: string
  description: string
  icons: Array<string | React.ReactNode>
  onClick: () => void
}

export const AccountType = ({ title, description, icons, onClick }: Props) => {
  return (
    <Container onClick={onClick}>
      <Row width='100%'>
        <Column
          alignItems='flex-start'
          width='100%'
        >
          <Row justifyContent='space-between'>
            <Row
              justifyContent='flex-start'
              gap='12px'
            >
              <Text
                variant='heading.h3'
                textColor='primary'
                textAlign='left'
              >
                {title}
              </Text>
              <NetworkIcons>
                {icons.map((icon, index) => (
                  <React.Fragment key={index}>
                    {typeof icon === 'string' ? (
                      <NetworkIcon name={icon} />
                    ) : (
                      icon
                    )}
                  </React.Fragment>
                ))}
              </NetworkIcons>
            </Row>
            <ArrowIconWrapper>
              <Icon name='arrow-right' />
            </ArrowIconWrapper>
          </Row>
          <Description
            variant='default.regular'
            textColor='secondary'
            textAlign='left'
          >
            {description}
          </Description>
        </Column>
      </Row>
    </Container>
  )
}
