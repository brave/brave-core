// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The full-viewport overlay that dims the page and highlights the target. It
// always lives in the page, since hit testing needs `elementFromPoint()`.

export const elementPickerOverlayStyle: string = /* CSS */ `
  :host {
    background: transparent;
    height: 100%;
    width: 100%;
    overflow: hidden;
  }

  svg {
    cursor: crosshair;
    box-sizing: border-box;
    height: 100%;
    width: 100%;
    top: 0;
    left: 0;
    position: absolute;
  }

  #darken {
    fill: rgba(0, 0, 0, 0.5);
  }

  .target {
    stroke: #3d39c8;
    stroke-width: 2px;
    fill: rgba(121, 116, 224, 0.25);
  }
`

export const elementPickerOverlayMarkup: string = /* HTML */ `
  <svg
    xmlns="http://www.w3.org/2000/svg"
    id="picker-ui"
  >
    <defs>
      <mask id="highlight-mask">
        <rect
          x="0"
          y="0"
          width="100%"
          height="100%"
          fill="white"
        ></rect>
      </mask>
    </defs>
    <rect
      id="darken"
      x="0"
      y="0"
      width="100%"
      height="100vh"
      mask="url(#highlight-mask)"
    ></rect>
  </svg>
`
