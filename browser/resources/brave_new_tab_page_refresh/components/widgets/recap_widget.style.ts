/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { color, font } from '@brave/nala/tokens/css/variables'
import { scoped } from '$web-common/scoped_css'

import recapGraphic from '../../assets/recap_graphic.svg'

export const style = scoped.css`
  & {
    position: relative;
    flex-grow: 1;
    display: flex;
    align-items: center;
    gap: 16px;
    padding-inline-end: 24px;
  }

  .close {
    --leo-icon-size: 16px;
    --leo-icon-color: ${color.icon.default};

    position: absolute;
    inset-block-start: 0;
    inset-inline-end: 0;
    z-index: 1;
    flex-grow: 0;
  }

  .graphic {
    flex: 0 0 auto;
    background-image: url(${recapGraphic});
    background-repeat: no-repeat;
    background-size: contain;
    width: 64px;
    height: 64px;
  }

  .content {
    flex: 1 1 auto;
    display: flex;
    flex-direction: column;
    gap: 4px;
  }

  .title {
    font: ${font.large.semibold};
    color: ${color.text.primary};
  }

  .text {
    font: ${font.default.regular};
    color: ${color.text.primary};

    a {
      color: inherit;
      text-decoration: underline;
      text-underline-position: under;

      &::after {
        content: '';
        position: absolute;
        inset: 0;
      }
    }
  }
`
