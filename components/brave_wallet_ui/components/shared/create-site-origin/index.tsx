// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.
import * as React from 'react'
import { getLocale } from '$web-common/locale'
import { BraveWallet } from '$wallet/constants/types'

export interface Props {
  originInfo: BraveWallet.OriginInfo | undefined
}

export const CreateSiteOrigin = (props: Props) => {
  const { originInfo } = props

  if (!originInfo) {
    return <span>{getLocale(S.BRAVE_WALLET_PANEL_TITLE)}</span>
  }

  const { originSpec, eTldPlusOne } = originInfo
  // The eTLD+1 is the host's suffix, so bold its last occurrence; it may also
  // appear earlier in the host (e.g. app.example.com.example.com).
  const index = eTldPlusOne ? originSpec.lastIndexOf(eTldPlusOne) : -1
  if (index === -1) {
    return <span>{originSpec}</span>
  }

  // Will inherit styling from parent container
  return (
    <span>
      {originSpec.slice(0, index)}
      <span style={{ fontWeight: 600 }}>{eTldPlusOne}</span>
      {originSpec.slice(index + eTldPlusOne.length)}
    </span>
  )
}

export const SiteOrigin = CreateSiteOrigin

export default CreateSiteOrigin
