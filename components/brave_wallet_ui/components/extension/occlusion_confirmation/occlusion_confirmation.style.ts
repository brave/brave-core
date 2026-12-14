// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import styled, { css } from 'styled-components'
import * as nala from '@brave/nala/tokens/css/variables'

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
      filter: blur(${nala.spacing.m});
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
  padding: ${nala.spacing['2Xl']};
  justify-content: space-between;
  /* Leo has no scrim token. This lets the blurred screen show through while
     following the theme. */
  background-color: color-mix(
    in srgb,
    ${nala.color.container.background} 90%,
    transparent
  );
`

export const IconTile = styled.div`
  --leo-icon-size: 40px;
  --leo-icon-color: ${nala.color.systemfeedback.warningIcon};
  display: flex;
  align-items: center;
  justify-content: center;
  width: 72px;
  height: 72px;
  border-radius: ${nala.radius.xl};
  background-color: ${nala.color.systemfeedback.warningBackground};
`

// Without a width the tooltip would not wrap before the edge of the screen.
export const Explanation = styled.div`
  max-width: calc(100vw - ${nala.spacing['6Xl']});
  text-align: start;
`
