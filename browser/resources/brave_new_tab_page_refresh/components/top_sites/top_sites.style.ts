/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import {
  color,
  duration,
  font,
  spacing,
} from '@brave/nala/tokens/css/variables'
import { scoped } from '$web-common/scoped_css'

export const collapsedTileColumnCount = 7
export const collapsedTileRowCount = 1
export const minTileColumnCount = 4
export const maxTileColumnCount = 12
export const maxTileRowCount = 2
export const tileWidth = 72
export const tileHeight = 82
export const nonGridWidth = 64

export const style = scoped.css`
  & {
    --self-tile-width: ${tileWidth}px;
    --self-tile-height: ${tileHeight}px;
    --self-tile-icon-size: 56px;
    --self-transition-duration: 180ms;

    width: 100%;
    container-type: inline-size;
  }

  .top-sites {
    display: flex;
    align-items: flex-start;
    gap: 8px;
    width: fit-content;
    margin: 0 auto;
  }

  .top-site-tiles-mask {
    --self-page-width:
      calc(var(--self-columns-per-page) * var(--self-tile-width));

    /* Do not add transform/filter/backdrop-filter/contain to this rule or
       any ancestor between it and the root selector above. Any of those
       properties establishes a new containing block for position:fixed
       descendants, which will result in embedded tooltips getting
       clipped. */
    position: relative;
    overflow-x: scroll;
    overflow-y: hidden;
    scrollbar-width: none;
    scroll-snap-type: x mandatory;
    scroll-snap-stop: always;
    overscroll-behavior: none;
    max-width: var(--self-page-width);
    max-height: fit-content;
    display: flex;
    gap: 16px;

    transition: max-width var(--self-transition-duration);
  }

  .top-site-tiles {
    display: flex;
    flex-direction: column;
    gap: 16px;
    align-items: center;
    scroll-snap-align: start;
    min-width: var(--self-page-width);
  }

  .top-site-row {
    display: flex;
  }

  .top-site-tile {
    width: var(--self-tile-width);
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 8px;
    text-decoration: none;

    .sorting & {
      transition: translate var(--self-transition-duration);
    }

    &.dragging {
      opacity: 0;
      transition: opacity var(--self-transition-duration);
    }
  }

  .top-site-icon {
    --leo-icon-size: 32px;
    --leo-icon-color: ${color.white};

    position: relative;
    margin: 0 calc((var(--self-tile-width) - var(--self-tile-icon-size)) / 2);
    width: var(--self-tile-icon-size);
    height: var(--self-tile-icon-size);
    padding: 12px;
    border-radius: 16px;
    background: rgba(217, 217, 222, 0.56);
    backdrop-filter: blur(50px);
    display: flex;
    align-items: center;
    justify-content: center;

    /* Gradient border */
    &::before {
      content: "";
      position: absolute;
      inset: 0;
      border-radius: 16px;
      padding: 1px;
      background: linear-gradient(
        156.52deg,
        rgba(0, 0, 0, 0.05) 2.12%,
        rgba(0, 0, 0, 0) 39%,
        rgba(0, 0, 0, 0) 54.33%,
        rgba(0, 0, 0, 0.15) 93.02%);
      mask:
        linear-gradient(#fff 0 0) content-box,
        linear-gradient(#fff 0 0);
      mask-composite: exclude;
    }

    img {
      width: 100%;
      height: auto;
      pointer-events: none;
    }
  }

  .top-site-tile:hover .top-site-icon {
    background: rgba(217, 217, 222, 0.66);
  }

  .top-site-tile:focus-visible {
    outline: none;

    .top-site-icon {
      background: rgba(217, 217, 222, 0.66);
    }
  }

  .top-site-title {
    color: ${color.white};
    width: 100%;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
    font: ${font.small.semibold};
    text-shadow: 0px 1px 4px rgba(0, 0, 0, 0.40);
    text-align: center;
  }

  .sponsored-site-tooltip {
    max-width: 320px;

    a {
      color: inherit;
    }
  }

  /* Collapses the tooltip's shadow-DOM bubble, which stays visible even
     when the text inside it is hidden. */
  .top-sites:has(:popover-open) {
    --leo-tooltip-background: transparent;
    --leo-tooltip-padding: 0;
    --leo-tooltip-shadow: none;
  }

  .top-sites:has(:popover-open) .sponsored-site-tooltip {
    display: none;
  }

  .top-site-ad-disclosure {
    overflow: hidden;
    white-space: nowrap;
    text-overflow: ellipsis;
    align-self: stretch;
    color: ${color.white};
    text-align: center;
    text-shadow: 0px 1px 4px rgba(0, 0, 0, 0.40);
    font-size: 10px;
    font-style: normal;
    font-weight: 400;
    line-height: 100%;
    letter-spacing: -0.08px;
    margin-top: -6px;
  }

  .left-spacer {
    flex: 0 0 24px;
  }

  .menu-button {
    --leo-icon-color: rgba(255, 255, 255, .8);
    --leo-icon-size: 24px;

    anchor-name: --top-sites-menu-button;

    height: var(--self-tile-icon-size);
    display: flex;
    align-items: center;
    opacity: 0;
    border-radius: 12px;
    visibility: hidden;
    pointer-events: none;

    transition: opacity var(--self-transition-duration);

    &:focus-visible {
      opacity: 1;
      background: rgba(255, 255, 255, .35);
      outline: none;
    }
  }

  .menu-divider {
    border-top: solid 1px ${color.divider.subtle};

    &:first-child, &:last-child {
      display: none;
    }
  }

  .top-sites-menu {
    position-anchor: --top-sites-menu-button;
    position-area: block-end span-inline-start;
    position-try-fallbacks: flip-inline, flip-block;
  }

  .top-site-context-menu-anchor {
    position: absolute;
    top: var(--self-context-menu-y, 0);
    left: var(--self-context-menu-x, 0);
    anchor-name: --top-site-context-menu-anchor;
  }

  .top-site-context-menu {
    position: absolute;
    position-anchor: --top-site-context-menu-anchor;
    position-area: block-end span-inline-end;
    position-try-fallbacks: flip-inline, flip-block;
    margin: -8px;
  }

  .page-nav {
    --leo-navdots-active-color: ${color.white};
    --leo-navdots-active-color-hover: ${color.material.regular};
    --leo-navdots-color: ${color.material.regular};
    --leo-navdots-color-hover: ${color.white};
    --leo-navdots-size: 10px;
    --leo-navdots-spacing: ${spacing.l};

    margin-top: ${spacing.l};
    opacity: 1;
    transition: opacity ${duration.xl};
    filter:
      drop-shadow(0 1px 2px ${color.elevation.secondary})
      drop-shadow(0 1px 3px ${color.elevation.secondary});

    @starting-style {
      opacity: 0;
    }
  }

  &:hover, :has(:popover-open) {
    .menu-button {
      opacity: 1;
      visibility: visible;
      pointer-events: auto;
    }
  }
`
