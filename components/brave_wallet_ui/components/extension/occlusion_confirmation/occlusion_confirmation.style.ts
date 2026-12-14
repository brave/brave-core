// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import styled, { css } from 'styled-components'
import * as leo from '@brave/nala/tokens/css/variables'
import Icon from '@brave/nala/react/icon'

// Shared Styles
import { Text } from '../../shared/style'

// These two stay around, with the same children inside, whether or not the
// panel was covered. Rendering something else instead would remount the screen
// and lose what the user had entered. While nothing was covered they take up no
// space of their own, so the screen lays out as if they were not there.

// Holds the screen that was covered, which sets the size, and the overlay that
// sits on top of it.
export const Wrapper = styled.div<{ $covered: boolean }>`
  display: contents;
  ${(p) =>
    p.$covered
    && css`
      display: flex;
      position: relative;
      width: fit-content;
    `}
`

// The covered screen only hints at what was hidden. Leo has no blur token, so
// the nearest spacing token sets the radius.
export const Background = styled.div<{ $covered: boolean }>`
  display: contents;
  ${(p) =>
    p.$covered
    && css`
      display: flex;
      filter: blur(${leo.spacing.m});
      pointer-events: none;
      user-select: none;
    `}
`

export const Overlay = styled.div`
  position: absolute;
  inset: 0;
  display: flex;
  flex-direction: column;
  box-sizing: border-box;
  padding: ${leo.spacing['2Xl']};
  /* Leo has no scrim token. This lets the blurred screen show through while
     following the theme. */
  background-color: color-mix(
    in srgb,
    ${leo.color.container.background} 70%,
    transparent
  );
`

export const Header = styled(Text)`
  font: ${leo.font.default.semibold};
  letter-spacing: ${leo.typography.letterSpacing.default};
  text-align: center;
`

export const Content = styled.div`
  flex: 1;
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: ${leo.spacing.xl};
`

export const IconTile = styled.div`
  display: flex;
  align-items: center;
  justify-content: center;
  width: ${leo.spacing['6Xl']};
  height: ${leo.spacing['6Xl']};
  border-radius: ${leo.radius.xl};
  background-color: ${leo.color.systemfeedback.warningBackground};
`

export const WarningIcon = styled(Icon).attrs({
  name: 'warning-circle-filled',
})`
  --leo-icon-size: ${leo.icon.xl};
  color: ${leo.color.systemfeedback.warningIcon};
`

export const TextGroup = styled.div`
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: ${leo.spacing.m};
`

export const Title = styled(Text)`
  font: ${leo.font.heading.h4};
  letter-spacing: ${leo.typography.letterSpacing.large};
  text-align: center;
`

export const Description = styled(Text)`
  font: ${leo.font.default.regular};
  letter-spacing: ${leo.typography.letterSpacing.default};
  text-align: center;
`

// Lets the button stretch across the screen.
export const Footer = styled.div`
  display: flex;
  flex-direction: column;
`

// Without a width the tooltip would not wrap before the edge of the screen.
export const Explanation = styled.div`
  max-width: calc(100vw - ${leo.spacing['6Xl']});
  text-align: start;
`
