// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import styled from 'styled-components'
import * as nala from '@brave/nala/tokens/css/variables'

// Assets
import AutofillCardGraphic from './autofill_card_background.jpg'
import MastercardMark from '$wallet/assets/svg-icons/mastercard.svg'
import VisaMark from '$wallet/assets/svg-icons/visa.svg'

// Shared Styles
import { CardBackground } from '../cards.style'
import { Text, WalletButton } from '$wallet/components/shared/style'

export const AutofillCardBackground = styled(CardBackground)`
  background-color: #050505;
  background-image:
    linear-gradient(
      180deg,
      color-mix(in srgb, ${nala.color.black} 5%, transparent) 0%,
      color-mix(in srgb, ${nala.color.black} 35%, transparent) 100%
    ),
    url(${AutofillCardGraphic});
  background-repeat: no-repeat;
  background-size: cover;
  background-position: center;
  /* Softens JPEG steps in the dark silk. Scaled so the blur stays inside
     the card edge. */
  filter: blur(2px);
  transform: scale(1.04);
`

export const SummaryProviderMark = styled.span`
  color: ${nala.color.white};
  font-weight: 700;
  font-style: italic;
  font-size: 13px;
  letter-spacing: 0.08em;
  line-height: 1;
  text-transform: uppercase;
`

export const MastercardLogo = styled.img.attrs({
  src: MastercardMark,
  alt: 'Mastercard',
})`
  height: 18px;
  width: auto;
`

export const VisaLogo = styled.img.attrs({
  src: VisaMark,
  alt: 'Visa',
})`
  height: 18px;
  width: auto;
  filter: brightness(0) invert(1);
`

export const FieldLabel = styled(Text)`
  letter-spacing: 0.06em;
  opacity: 0.72;
  text-transform: uppercase;
`

export const CardNumberValue = styled(Text)`
  font-variant-numeric: slashed-zero tabular-nums;
  letter-spacing: 0.05em;
`

export const CardDetailValue = styled(Text)`
  font-variant-numeric: slashed-zero tabular-nums;
`

export const IconButton = styled(WalletButton)`
  --leo-icon-size: 14px;
  --leo-icon-color: ${nala.color.white};
  display: flex;
  align-items: center;
  justify-content: center;
  padding: 0;
  border: none;
  background: transparent;
  color: ${nala.color.white};
  cursor: pointer;
`

export const DetailsButton = styled(WalletButton)`
  --leo-icon-size: 14px;
  --leo-icon-color: ${nala.color.white};
  display: flex;
  align-items: center;
  gap: 6px;
  flex-shrink: 0;
  padding: 6px 10px;
  border: 1px solid color-mix(in srgb, ${nala.color.white} 18%, transparent);
  border-radius: ${nala.radius.full};
  background-color: color-mix(in srgb, ${nala.color.black} 42%, transparent);
  color: ${nala.color.white};
  font: ${nala.font.small.regular};
  cursor: pointer;
`
