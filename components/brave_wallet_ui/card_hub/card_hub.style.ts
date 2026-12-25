// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as nala from '@brave/nala/tokens/css/variables'
import styled from 'styled-components'
import NalaButton from '@brave/nala/react/button'

// Assets
import WalletLogoLight from '$wallet/assets/svg-icons/wallet_logo_light.svg'
import WalletLogoDark from '$wallet/assets/svg-icons/wallet_logo_dark.svg'

// Shared Styles
import { Column, WalletButton } from '$wallet/components/shared/style'

export const Wrapper = styled(Column)<{ $clip?: boolean }>`
  position: relative;
  overflow: ${(p) => (p.$clip ? 'hidden' : 'visible')};
  background-color: ${nala.color.page.background};
`

export const HubChrome = styled.div<{ $inactive?: boolean }>`
  width: 100%;
  opacity: ${(p) => (p.$inactive ? 0 : 1)};
  pointer-events: ${(p) => (p.$inactive ? 'none' : 'auto')};
  transition: opacity ${nala.duration.m} ${nala.easing.out};

  @media (prefers-reduced-motion: reduce) {
    transition: none;
  }
`

export const DetailsHeader = styled.div`
  width: 100%;
`

export const ScreenPane = styled.div`
  position: absolute;
  inset: 0;
  z-index: 4;
  display: flex;
  flex-direction: column;
  overflow: auto;
  background-color: ${nala.color.page.background};
`

export const DetailsPane = styled.div<{ $visible?: boolean }>`
  position: absolute;
  inset: 0;
  z-index: 1;
  display: flex;
  flex-direction: column;
  align-items: stretch;
  pointer-events: ${(p) => (p.$visible ? 'auto' : 'none')};
  opacity: ${(p) => (p.$visible ? 1 : 0)};
  transition: opacity ${nala.duration.m} ${nala.easing.out};

  @media (prefers-reduced-motion: reduce) {
    transition: none;
  }
`

export const CardSlot = styled.div`
  width: 100%;
  height: var(--card-height, 220px);
  visibility: hidden;
  pointer-events: none;
`

export const StackItem = styled.div<{ $faded?: boolean }>`
  position: relative;
  z-index: 0;
  opacity: ${(p) => (p.$faded ? 0 : 1)};
  pointer-events: ${(p) => (p.$faded ? 'none' : 'auto')};
  transform: translateY(var(--stack-shift, 0px));
  transition:
    opacity ${nala.duration.m} ${nala.easing.out},
    transform 140ms ${nala.easing.out};

  &[data-selected='true'] {
    z-index: 2;
  }

  &[data-returning='true'] {
    opacity: 1;
    pointer-events: none;
    transition: none;
  }

  @media (prefers-reduced-motion: reduce) {
    transition: none;
  }
`

export const WalletLogo = styled.div`
  height: 32px;
  width: 100px;
  background-image: url(${WalletLogoLight});
  background-size: cover;
  @media (prefers-color-scheme: dark) {
    background-image: url(${WalletLogoDark});
  }
`

export const CardStack = styled.div<{ $frozen?: boolean }>`
  --card-peek: 70px;
  --autofill-peek: 48px;
  --card-hover-lift: 14px;
  --card-lift: 0px;

  display: flex;
  flex-direction: column;
  width: 100%;
  perspective: 900px;
  perspective-origin: 50% 30%;
  /* Allow tilted cards to project out of the stack. */
  overflow: visible;
  padding-top: var(--card-hover-lift);
  margin-top: calc(-1 * var(--card-hover-lift));

  & > * + * {
    margin-top: calc(var(--card-peek) - var(--card-height, 220px));
  }

  /* The card after a saved card covers more of it, so only the summary
     row stays visible. */
  & > [data-compact='true'] + * {
    margin-top: calc(var(--autofill-peek) - var(--card-height, 220px));
  }

  ${(p) =>
    p.$frozen
      ? `
    position: relative;
    z-index: 2;
    pointer-events: none;
    & > *:hover {
      --card-lift: 0px;
    }
  `
      : `
    & > *:hover {
      --card-lift: calc(-1 * var(--card-hover-lift));
    }
  `}
`

export const FabButton = styled(WalletButton)`
  --leo-icon-size: 20px;
  --leo-icon-color: ${nala.color.icon.default};
  display: flex;
  align-items: center;
  justify-content: center;
  flex-direction: row;
  cursor: pointer;
  outline: none;
  background: none;
  border: none;
  padding: 0px;

  background-color: rgba(255, 255, 255, 0.5);
  border-radius: ${nala.radius.full};
  box-shadow: 0px 0px 10px rgba(0, 0, 0, 0.05);
  height: 32px;
  width: 32px;
  transition: box-shadow 0.2s ease-in-out;
  &:hover {
    box-shadow: 0px 0px 16px rgba(0, 0, 0, 0.08);
  }
  @media (prefers-color-scheme: dark) {
    background-color: ${nala.color.container.highlight};
    border: 1px solid ${nala.color.divider.subtle};
    box-shadow: none;
    &:hover {
      background-color: ${nala.color.divider.faint};
    }
  }
`

export const Button = styled(NalaButton)`
  --leo-button-color: ${nala.color.black};
  @media (prefers-color-scheme: dark) {
    /* A set --leo-button-color forces the filled label to white. */
    --leo-button-color: unset;
    --leo-color-button-background: ${nala.color.primitive.neutral['90']};
    --leo-color-schemes-on-primary: ${nala.color.black};
    --leo-color-text-interactive: ${nala.color.text.primary};
  }
`
