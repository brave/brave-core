/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { color, easing, font, spacing } from '@brave/nala/tokens/css/variables'
import { addStyles, scoped } from '$web-common/scoped_css'
import { wideBreakpoint } from './breakpoints'

import backgroundImage from '../assets/welcome_background.webp'
import darkBackgroundImage from '../assets/welcome_background_dark.webp'

// Both theme backgrounds are loaded and decoded up front, and kept referenced
// so they stay cached, so that a theme change swaps the background immediately
// instead of waiting for the other image to load.
const preloadedBackgrounds = new Set<HTMLImageElement>()
for (const src of [backgroundImage, darkBackgroundImage]) {
  const image = new Image()
  image.src = src
  image.decode().catch(() => {})
  preloadedBackgrounds.add(image)
}

// The average color of each background image, shown until the image paints.
const backgroundColor = '#afa19e'
const darkBackgroundColor = '#2e2421'

const cardRadius = '40px'
const cardMorphDuration = '400ms'
const cardMorphEasing = 'cubic-bezier(0.32, 0.72, 0, 1)'
const enterEasing = 'cubic-bezier(0.23, 1, 0.32, 1)'

export const style = scoped.css`
  & {
    color-scheme: light dark;
    display: flex;
    flex-direction: column;
    align-items: center;
    justify-content: center;
    min-height: 100vh;
    background: ${backgroundColor} url(${backgroundImage}) center / cover
      no-repeat;
    padding: ${spacing.xl};
  }

  @media (prefers-color-scheme: dark) {
    & {
      background-color: ${darkBackgroundColor};
      background-image: url(${darkBackgroundImage});
    }
  }

  .welcome-container {
    position: relative;
    max-width: 1130px;
    min-width: min-content;
    max-height: 720px;
    width: 100%;
    height: calc(100dvh - 2 * ${spacing.xl});
    background-color: ${color.material.thick};
    border-radius: ${cardRadius};
    backdrop-filter: blur(35px);
    overflow: hidden;
    view-transition-name: welcome-card;
    view-transition-group: contain;
    transition:
      opacity 400ms ${enterEasing},
      transform 400ms ${enterEasing};

    @starting-style {
      opacity: 0;
      transform: translateY(8px) scale(0.98);
    }
  }

  &[data-step=welcome] {
    .welcome-container {
      max-width: 500px;
      height: auto;
    }
  }

  @media (prefers-reduced-motion: reduce) {
    .welcome-container {
      transition: opacity 200ms ${easing.out};
    }
  }
`

// Step changes are animated with a view transition (see `App`). The card
// resizes between steps while the outgoing step slides out and the incoming
// step slides in, clipped to the card. These rules target view transition
// pseudo-elements, which live on the document root and can't be scoped.
addStyles(
  'welcome-page-view-transitions',
  `
  ::view-transition {
    --welcome-step-direction: 1;
  }

  html:active-view-transition-type(backward)::view-transition {
    --welcome-step-direction: -1;
  }

  html[dir=rtl]::view-transition {
    --welcome-step-direction: -1;
  }

  html[dir=rtl]:active-view-transition-type(backward)::view-transition {
    --welcome-step-direction: 1;
  }

  ::view-transition-group(welcome-card),
  ::view-transition-group-children(welcome-card) {
    border-radius: ${cardRadius};
    animation-duration: ${cardMorphDuration};
    animation-timing-function: ${cardMorphEasing};
  }

  /* The card surface is painted on its group instead of using its snapshots,
     so that its rounded corners don't stretch as it resizes. The browser moves
     the card's backdrop-filter onto the group, and the group's backdrop is the
     root snapshot, so the root must stay captured for the blur to show. */
  ::view-transition-group(welcome-card) {
    background-color: ${color.material.thick};
  }

  ::view-transition-old(welcome-card),
  ::view-transition-new(welcome-card) {
    display: none;
  }

  ::view-transition-group-children(welcome-card) {
    overflow: clip;
  }

  ::view-transition-old(.welcome-step) {
    animation: welcome-step-exit 150ms ${easing.in} both;
  }

  ::view-transition-new(.welcome-step) {
    animation: welcome-step-enter 300ms ${enterEasing} both;
  }

  @keyframes welcome-step-exit {
    to {
      opacity: 0;
      transform: translateX(calc(-16px * var(--welcome-step-direction)));
    }
  }

  @keyframes welcome-step-enter {
    from {
      opacity: 0;
      transform: translateX(calc(24px * var(--welcome-step-direction)));
    }
  }

  @keyframes welcome-step-fade-out {
    to { opacity: 0; }
  }

  @keyframes welcome-step-fade-in {
    from { opacity: 0; }
  }

  @media (prefers-reduced-motion: reduce) {
    ::view-transition-group(welcome-card),
    ::view-transition-group-children(welcome-card) {
      animation: none;
    }

    ::view-transition-old(.welcome-step) {
      animation: welcome-step-fade-out 150ms ${easing.out} both;
    }

    ::view-transition-new(.welcome-step) {
      animation: welcome-step-fade-in 150ms ${easing.out} both;
    }
  }
`,
)

style.passthrough.css`
  & {
    font: ${font.default.regular};
    color: ${color.text.primary};
  }

  h1, h2, h3, h4, p {
    margin: 0;
    text-wrap: pretty;
  }

  h1 {
    font: ${font.heading.h1};
  }

  h2 {
    font: ${font.heading.h2};
  }

  h3 {
    font: ${font.heading.h3};
  }

  h4 {
    font: ${font.heading.h4};
  }

  button {
    margin: 0;
    padding: 0;
    background: 0;
    border: none;
    text-align: unset;
    width: unset;
    font: inherit;
    cursor: pointer;

    &:disabled {
      cursor: default;
    }
  }

  .step-view {
    display: flex;
    flex-direction: column;
    height: 100%;
    view-transition-name: match-element;
    view-transition-class: welcome-step;
  }

  .step-content {
    flex: 1 1 auto;
    min-height: 0;
    display: flex;
    flex-direction: column;
    padding: ${spacing['4Xl']};
    gap: ${spacing['2Xl']};
    overflow-y: auto;
  }

  .step-text {
    font: ${font.large.regular};
    display: flex;
    flex-direction: column;
    gap: ${spacing['2Xl']};

    a {
      color: inherit;
      text-decoration: underline;
    }
  }

  .step-header {
    --leo-icon-size: 52px;

    padding-bottom: calc(${spacing['4Xl']} - ${spacing['2Xl']});
  }

  .step-ui {
    flex: 1 1 auto;
  }

  .step-view footer {
    width: 100%;
    padding: ${spacing['2Xl']};
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: ${spacing['m']};
    background:
      linear-gradient(to bottom, ${color.material.thick}, transparent);

    .forward {
      margin-left: auto;
      display: flex;
      gap: ${spacing['m']};
      align-items: center;
      text-align: end;

      leo-button[kind=filled]:last-child {
        min-width: 240px;
      }
    }
  }

  @media (min-width: ${wideBreakpoint}) {
    .step-content {
      flex-direction: row;
      gap: ${spacing['4Xl']};
    }

    .step-text {
      max-width: 350px;
      align-self: stretch;
    }

    .step-ui {
      align-self: safe center;
    }
  }
`
