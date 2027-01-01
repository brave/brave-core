// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'

// Utils
import { getLocale } from '$web-common/locale'

// Components
import { Header } from '../header/header'

// Styled Components
import { CardSlot, DetailsHeader, DetailsPane } from '../../card_hub.style'
import { Column } from '$wallet/components/shared/style'

interface Props {
  visible: boolean
  slotRef: React.Ref<HTMLDivElement>
  onBack?: () => void
}

export const AutofillCardDetails = (props: Props) => {
  const { visible, slotRef, onBack } = props

  return (
    <DetailsPane $visible={visible}>
      <DetailsHeader>
        <Header
          title={getLocale(S.BRAVE_WALLET_AUTOFILL_CARD_DETAILS)}
          onBack={onBack}
        />
      </DetailsHeader>
      <Column
        width='100%'
        flex={1}
        justifyContent='center'
        padding='0 16px 16px 16px'
      >
        <CardSlot ref={slotRef} />
      </Column>
    </DetailsPane>
  )
}
