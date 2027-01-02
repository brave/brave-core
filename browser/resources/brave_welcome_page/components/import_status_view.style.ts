/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import {
  color,
  duration,
  easing,
  effect,
  radius,
  spacing,
} from '@brave/nala/tokens/css/variables'
import { scoped } from '$web-common/scoped_css'
import { wideBreakpoint } from './breakpoints'

// A slight overshoot, so that each check lands with a small pop.
const successEasing = 'cubic-bezier(0.34, 1.36, 0.64, 1)'

export const style = scoped.css`
  & {
    min-height: 0;
    display: flex;
    flex-direction: column;
    align-items: stretch;
    gap: 24px;
  }

  .header {
    --leo-icon-size: 40px;
    --leo-progressring-size: 24px;

    flex: 0 0 auto;
    padding: ${spacing['2Xl']} ${spacing['3Xl']};
    border-radius: ${radius.xl};
    background: ${color.material.regular};
    display: flex;
    align-items: center;
    justify-content: center;
    gap: ${spacing['2Xl']};

    .carats {
      --leo-icon-size: 24px;

      display: flex;
      align-items: center;

      > :first-child {
        opacity: 0.5;
      }

      > :nth-child(2) {
        opacity: 0.75;
      }
    }

    .source-icon {
      filter: grayscale(0);
      opacity: 1;
      transition:
        filter ${duration.l} ${easing.inOut},
        opacity ${duration.l} ${easing.inOut};
    }

    .brave-icon {
      position: relative;
    }

    leo-progressring, .success-icon {
      position: absolute;
      inset-block-start: 24px;
      inset-inline-start: 24px;
    }

    leo-progressring {
      border-radius: ${radius.full};
      background: ${color.container.background};
      box-shadow: ${effect.elevation['01']};
    }
  }

  &[data-import-status='succeeded'] .source-icon {
    filter: grayscale(1);
    opacity: 0.5;
  }

  .data-types {
    --leo-icon-size: 24px;
    --leo-progressring-size: 24px;
  }

  .data-type-name {
    flex: 1 1 auto;
  }

  .success-icon {
    --leo-icon-size: 24px;
    color: ${color.systemfeedback.successIcon};
    transition:
      opacity 300ms ${successEasing},
      transform 300ms ${successEasing};

    @starting-style {
      opacity: 0;
      transform: scale(0.6);
    }
  }

  /* The header check leads, then the list checks follow one by one. */
  .list .success-icon {
    transition-delay: calc(80ms + min(var(--index, 0), 5) * 40ms);
  }

  @media (prefers-reduced-motion: reduce) {
    .success-icon {
      transition: opacity 150ms ${easing.out};
    }
  }

  @media (min-width: ${wideBreakpoint}) {
    & {
      max-height: 100%;
      overflow: hidden;
    }

    .data-types {
      flex: 1 1 auto;
      min-height: 0;
      overflow-y: auto;
    }
  }
`
