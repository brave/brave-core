/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import {
  color,
  duration,
  easing,
  radius,
  spacing,
} from '@brave/nala/tokens/css/variables'
import { scoped } from '$web-common/scoped_css'
import { wideBreakpoint } from './breakpoints'

export const style = scoped.css`
  @media (min-width: ${wideBreakpoint}) {
    .step-content {
      min-height: 0;
      overflow: hidden;
    }

    .step-ui {
      min-height: 0;
      display: flex;
      flex-direction: column;
      justify-content: center;
      align-self: stretch;
    }
  }
`

style.passthrough.css`
  .step-ui[data-animate-view-changes] > * {
    transition:
      opacity ${duration.m} ${easing.out},
      transform ${duration.m} ${easing.out};

    @starting-style {
      opacity: 0;
      transform: translateY(6px);
    }
  }

  @media (prefers-reduced-motion: reduce) {
    .step-ui[data-animate-view-changes] > * {
      transition: opacity ${duration.m} ${easing.out};
    }
  }

  .data-types {
    padding: ${spacing['3Xl']};
    border-radius: ${radius.xl};
    background: ${color.material.regular};
    display: flex;
    flex-direction: column;
    gap: ${spacing['3Xl']};

    h4 {
      opacity: 0.9;
    }

    .list {
      border-radius: ${radius.m};
      border: solid 1px ${color.divider.subtle};
      display: flex;
      flex-direction: column;

      > * {
        padding: ${spacing.l} ${spacing.xl};
        border-bottom: solid 1px ${color.divider.subtle};
        display: flex;
        align-items: center;
        gap: ${spacing.xl};
        line-height: 24px;

        &:last-child {
          border-bottom: none;
        }
      }
    }
  }
`
