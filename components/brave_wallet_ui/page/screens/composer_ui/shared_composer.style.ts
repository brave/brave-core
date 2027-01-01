// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import styled from 'styled-components'
import * as leo from '@brave/nala/tokens/css/variables'
import Icon from '@brave/nala/react/icon'
import Alert from '@brave/nala/react/alert'
import LeoButton from '@brave/nala/react/button'

// Shared Styles
import {
  Column,
  WalletButton,
  Row,
  AssetIconFactory,
  AssetIconProps,
  Text,
} from '../../../components/shared/style'
import {
  layoutPanelWidth, //
} from '$wallet/page/components/wallet_page_wrapper/wallet_page_wrapper.style'

export const ToSectionBackground = styled(Column)<{
  tokenColor?: string
  isSidePanel?: boolean
}>`
  --default-background: ${(p) =>
    p.tokenColor ?? leo.color.container.interactive};
  @media (prefers-color-scheme: dark) {
    --default-background: ${(p) =>
      p.tokenColor ?? leo.color.container.highlight};
  }
  --background-color: ${(p) => p.tokenColor ?? 'var(--default-background)'};
  border-radius: ${(p) => (p.isSidePanel ? '0px' : '0px 0px 24px 24px')};
  background-color: var(--background-color);
  height: 100%;

  @media screen and (max-width: ${layoutPanelWidth}px) {
    border-radius: 0px;
  }
`

export const ToSectionWrapper = styled(Column)`
  padding: 0px 24px;
  @media screen and (max-width: ${layoutPanelWidth}px) {
    padding: 0px 16px;
  }
`

export const Input = styled.input`
  font: ${leo.font.default.regular};
  outline: none;
  background-image: none;
  box-shadow: none;
  border: none;
  color: ${leo.color.text.primary};
  padding: 0px;
  -webkit-box-shadow: none;
  -moz-box-shadow: none;
  background-color: transparent;
  /* Hide number input spin buttons */
  appearance: textfield;
  -moz-appearance: textfield;
  ::placeholder {
    color: ${leo.color.text.tertiary};
  }
  :focus {
    outline: none;
  }
  &::-webkit-inner-spin-button,
  &::-webkit-outer-spin-button {
    -webkit-appearance: none;
    appearance: none;
    margin: 0;
    display: none;
  }
`

export const AmountInput = styled(Input)<{
  hasError: boolean
}>`
  color: ${(p) =>
    p.hasError ? leo.color.systemfeedback.errorText : leo.color.text.primary};
  font-weight: 500;
  font-size: 32px;
  line-height: 42px;
  text-align: right;
  width: 100%;
`

export const PresetButton = styled(WalletButton)`
  font: ${leo.font.xSmall.semibold};
  outline: none;
  border: none;
  background-color: ${leo.color.neutral[10]};
  border-radius: 4px;
  font-size: 10px;
  font-weight: 700;
  padding: 4px 6px;
  color: ${leo.color.neutral[50]};
  text-transform: uppercase;
  cursor: pointer;
`

export const ReviewButtonRow = styled(Row)<{
  isMobile?: boolean
}>`
  position: ${(p) => (p.isMobile ? 'sticky' : 'unset')};
  bottom: ${(p) => (p.isMobile ? '0' : 'unset')};
  max-width: 360px;
  background-color: ${leo.color.container.background};
  @media screen and (max-width: ${layoutPanelWidth}px) {
    max-width: unset;
  }
`

export const ReviewButtonBackground = styled(Row)`
  background-color: var(--background-color);
  padding-bottom: 24px;
  @media screen and (max-width: ${layoutPanelWidth}px) {
    padding: 0px 16px 16px 16px;
  }
`

export const AssetIcon = AssetIconFactory<AssetIconProps>({
  width: '40px',
  height: 'auto',
})

export const CaratIcon = styled(Icon).attrs({
  name: 'carat-right',
})`
  --leo-icon-size: 24px;
  color: inherit;
  margin-left: 8px;
`

export const ButtonText = styled(Text)`
  overflow: hidden;
  color: inherit;
  white-space: pre-wrap;
  word-break: break-all;
  font-weight: 500;
`

export const Button = styled(WalletButton)<{
  isPlaceholder: boolean
}>`
  cursor: pointer;
  display: flex;
  outline: none;
  border: none;
  flex-direction: row;
  align-items: center;
  justify-content: center;
  background-color: transparent;
  padding: 10px 0px;
  color: ${(p) =>
    p.isPlaceholder ? leo.color.text.interactive : leo.color.text.primary};
  white-space: nowrap;
  :disabled {
    cursor: not-allowed;
    color: ${leo.color.text.tertiary};
  }
  &:hover:not([disabled]) {
    color: ${leo.color.text.interactive};
  }
`

export const AlertMessage = styled(Alert)`
  --leo-alert-center-width: 100%;
  margin-bottom: 16px;
`

export const AlertMessageButton = styled(LeoButton)`
  --leo-button-padding: 0px;
`

export const AlertMessageWrapper = styled(Row)`
  flex-wrap: wrap;
`
