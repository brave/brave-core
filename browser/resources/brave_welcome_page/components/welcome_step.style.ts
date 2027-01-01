/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { color } from '@brave/nala/tokens/css/variables'
import { scoped } from '$web-common/scoped_css'

export const style = scoped.css`
  .step-content {
    flex-direction: column;
    align-items: center;
  }

  .step-text {
    max-width: none;
    align-self: stretch;
    text-align: center;

    p {
      color: ${color.text.secondary};
    }
  }

  .step-header {
    --leo-icon-size: 96px;

    display: flex;
    justify-content: center;
  }

  & footer {
    background: linear-gradient(
      to bottom,
      color-mix(in srgb, ${color.material.thick} 50%, transparent),
      transparent
    );

    .forward {
      flex: 1 1 auto;
      justify-content: flex-end;

      leo-button[kind=filled]:last-child {
        flex: 1 1 auto;
        min-width: 0;
      }
    }
  }
`
