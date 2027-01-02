// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import styled from 'styled-components'
import { color, font } from '@brave/nala/tokens/css/variables'
import ProgressRing from '@brave/nala/react/progressRing'
import LeoDropdown from '@brave/nala/react/dropdown'
import Icon from '@brave/nala/react/icon'

// Shared Styles
import {
  layoutPanelWidth, //
} from '$wallet/page/components/wallet_page_wrapper/wallet_page_wrapper.style'
import { Column, Row } from '../../../components/shared/style'

// Side panel keeps the narrow layout at every width. The media queries still
// cover the popup and other windows that are actually narrower than
// layoutPanelWidth.
type SidePanelProp = { isSidePanel?: boolean }

const forSidePanel = (styles: string) => (p: SidePanelProp) =>
  p.isSidePanel ? styles : ''

const contentWrapperPanelStyles = `
  padding: 8px;
`

const controlPanelPanelStyles = `
  border-radius: 16px;
  padding: 8px 20px 20px 20px;
  background-color: ${color.container.background};
  justify-content: flex-start;
  margin-bottom: 8px;
`

const serviceProvidersPanelStyles = `
  gap: 8px;
  border-radius: 16px;
  background-color: ${color.container.background};
  padding: 8px;
`

export const ContentWrapper = styled(Column)<SidePanelProp>`
  ${forSidePanel(contentWrapperPanelStyles)}
  @media screen and (max-width: ${layoutPanelWidth}px) {
    ${contentWrapperPanelStyles}
  }
`

export const ControlPanel = styled(Row)<SidePanelProp>`
  gap: 16px;
  justify-content: space-between;
  align-items: flex-start;
  overflow: hidden;
  flex-wrap: wrap;
  padding: 0px 12px;
  ${forSidePanel(controlPanelPanelStyles)}
  @media screen and (max-width: ${layoutPanelWidth}px) {
    ${controlPanelPanelStyles}
  }
`

export const ServiceProvidersWrapper = styled(Column)<SidePanelProp>`
  flex: 1;
  gap: 16px;
  ${forSidePanel(serviceProvidersPanelStyles)}
  @media screen and (max-width: ${layoutPanelWidth}px) {
    ${serviceProvidersPanelStyles}
  }
`

export const LoaderText = styled.p`
  color: ${color.text.primary};
  font: ${font.default.regular};
  text-align: center;
`

export const Loader = styled(ProgressRing).attrs({
  mode: 'indeterminate',
})`
  --leo-progressring-size: 32px;
`

const dividerPanelStyles = `
  display: none;
`

export const Divider = styled.div<SidePanelProp>`
  width: 100%;
  height: 1px;
  background-color: ${color.divider.subtle};
  margin: 40px 0px 24px 0px;
  ${forSidePanel(dividerPanelStyles)}
  @media screen and (max-width: ${layoutPanelWidth}px) {
    ${dividerPanelStyles}
  }
`

export const PaymentMethodIcon = styled.img`
  width: 20px;
  height: 20px;
  margin-right: 8px;
`

const searchAndFilterRowPanelStyles = `
  gap: 2px;
`

const searchBarWrapperPanelStyles = `
  max-width: unset;
`

const dropdownRowPanelStyles = `
  width: 100%;
  gap: 4px;
`

const dropdownPanelStyles = `
  width: 100%;
  text-overflow: ellipsis;
  white-space: nowrap;
`

export const SearchAndFilterRow = styled(Row)<SidePanelProp>`
  gap: 12px;
  flex-wrap: wrap;
  ${forSidePanel(searchAndFilterRowPanelStyles)}
  @media screen and (max-width: ${layoutPanelWidth}px) {
    ${searchAndFilterRowPanelStyles}
  }
`

export const SearchBarWrapper = styled(Row)<SidePanelProp>`
  max-width: 200px;
  ${forSidePanel(searchBarWrapperPanelStyles)}
  @media screen and (max-width: ${layoutPanelWidth}px) {
    ${searchBarWrapperPanelStyles}
  }
`

export const DropdownRow = styled(Row)<SidePanelProp>`
  width: unset;
  gap: 12px;
  ${forSidePanel(dropdownRowPanelStyles)}
  @media screen and (max-width: ${layoutPanelWidth}px) {
    ${dropdownRowPanelStyles}
  }
`

export const Dropdown = styled(LeoDropdown).attrs<SidePanelProp>((p) => ({
  size:
    p.isSidePanel || window.innerWidth <= layoutPanelWidth ? 'small' : 'normal',
}))<SidePanelProp>`
  width: unset;
  color: ${color.text.primary};
  ${forSidePanel(dropdownPanelStyles)}
  @media screen and (max-width: ${layoutPanelWidth}px) {
    ${dropdownPanelStyles}
  }
`

export const InfoIconWrapper = styled(Column)`
  width: 56px;
  height: 56px;
  border-radius: 100%;
  background-color: ${color.page.background};
`

export const InfoIcon = styled(Icon).attrs({ name: 'info-outline' })`
  --leo-icon-color: ${color.icon.default};
  --leo-icon-size: 24px;
`
