// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import styled from 'styled-components'
import * as leo from '@brave/nala/tokens/css/variables'

// Assets
import LinesLight from './assets/portfolio_lines_background_light.png'
import LinesDark from './assets/portfolio_lines_background_dark.png'
import ConnectionDotsBackground from './assets/connection_dots_background.svg'

// Shared Styles
import { Row } from '$wallet/components/shared/style'

const minCardHeight = 466
export const maxCardWidth = 768
const layoutSmallCardBottom = 67
export const layoutSmallWidth = 1100
export const layoutPanelWidth = 660
export const layoutTopPosition = 68
// navSpace and navWidth need to be defined here to prevent circular imports.
export const navWidth = 250

// Side panel keeps this radius at every width. The viewport query below only
// covers widths up to layoutPanelWidth, and the panel can be resized wider.
const getPanelBorderRadius = (p: {
  noBorderRadius?: boolean
  hideCardHeader?: boolean
  usePanelCard?: boolean
}) =>
  p.noBorderRadius
    ? '0px'
    : p.hideCardHeader || p.usePanelCard
      ? '24px 24px 0px 0px'
      : '0px'

export const Wrapper = styled.div<{
  noPadding?: boolean
  noTopPosition?: boolean
}>`
  --layout-top-position: ${(p) => (p.noTopPosition ? 0 : layoutTopPosition)}px;
  position: fixed;
  top: 0px;
  bottom: 0px;
  left: 0px;
  right: 0px;
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: flex-start;
  overflow: hidden;
  z-index: 10;
  padding: ${(p) => (p.noPadding ? '0px' : `var(--layout-top-position) 0px`)};
`

export const LayoutCardWrapper = styled.div<{
  hideNav?: boolean
  hideCardHeader?: boolean
  headerHeight: number
  padding?: string
  isSidePanel?: boolean
}>`
  --header-top-position: calc(
    var(--layout-top-position) + ${(p) => p.headerHeight}px
  );
  --no-header-top-position: var(--layout-top-position);
  --top-position: ${(p) =>
    p.hideCardHeader
      ? 'var(--no-header-top-position)'
      : 'var(--header-top-position)'};
  --bottom-position: ${(p) =>
    p.hideNav || p.isSidePanel ? 0 : layoutSmallCardBottom}px;
  /*
    (100vw / 2) - (${maxCardWidth}px / 2) makes the card body perfectly centered
    horizontally in the browser window.
  */
  --left-padding-without-nav: calc((100vw / 2) - (${maxCardWidth}px / 2));
  /*
    + (${navWidth}px / 2) is to then adjust the card body
    to the right to be centered with the nav.
  */
  --left-padding-with-nav: calc(
    var(--left-padding-without-nav) + (${navWidth}px / 2)
  );
  display: flex;
  flex-direction: column;
  justify-content: flex-start;
  align-items: flex-start;
  top: var(--top-position);
  bottom: 0px;
  position: absolute;
  width: 100%;
  overflow-x: hidden;
  overflow-y: auto;
  padding: ${(p) =>
    p.isSidePanel ? '0px' : (p.padding ?? '0px 0px 32px 0px')};
  &::-webkit-scrollbar {
    display: none;
  }
  padding-left: ${(p) =>
    p.isSidePanel
      ? '0px'
      : p.hideNav
        ? 'var(--left-padding-without-nav)'
        : 'var(--left-padding-with-nav)'};
  @media screen and (max-width: ${layoutSmallWidth}px) {
    bottom: var(--bottom-position);
    padding: ${(p) => (p.isSidePanel ? '0px' : '0px 32px 32px 32px')};
    align-items: center;
  }
  @media screen and (max-width: ${layoutPanelWidth}px) {
    padding: 0px;
  }
`

export const ContainerCard = styled.div<{
  noPadding?: boolean
  hideCardHeader?: boolean
  noMinCardHeight?: boolean
  noBorderRadius?: boolean
  useDarkBackground?: boolean
  useFullHeight?: boolean
  noBackground?: boolean
  usePanelCard?: boolean
  isSidePanel?: boolean
}>`
  display: flex;
  flex: none;
  flex-direction: column;
  background-color: ${(p) =>
    p.noBackground
      ? 'unset'
      : p.useDarkBackground
        ? leo.color.page.background
        : leo.color.container.background};
  border-radius: ${(p) =>
    p.isSidePanel
      ? getPanelBorderRadius(p)
      : p.hideCardHeader
        ? '24px'
        : '0px 0px 24px 24px'};
  box-shadow: 0px 1px 4px rgba(0, 0, 0, 0.07);
  box-sizing: border-box;
  justify-content: flex-start;
  align-items: center;
  padding: ${(p) => (p.noPadding ? 0 : 20)}px;
  width: 100%;
  min-height: ${(p) =>
    p.isSidePanel
      ? 'calc(100svh - var(--bottom-position) - var(--top-position))'
      : p.noMinCardHeight
        ? 'unset'
        : `${minCardHeight}px`};
  height: ${(p) =>
    p.useFullHeight ? 'calc(100svh - var(--top-position))' : 'unset'};
  max-width: ${(p) => (p.isSidePanel ? 'unset' : `${maxCardWidth}px`)};
  position: relative;
  @media screen and (max-width: ${layoutSmallWidth}px) {
    max-width: unset;
    width: 100%;
    height: ${(p) =>
      p.useFullHeight
        ? 'calc(100svh - var(--top-position) - var(--bottom-position))'
        : 'unset'};
  }
  @media screen and (max-width: ${layoutPanelWidth}px) {
    min-height: calc(100svh - var(--bottom-position) - var(--top-position));
    padding: ${(p) => (p.noPadding ? 0 : 16)}px;
    border-radius: ${(p) => getPanelBorderRadius(p)};
  }
`

export const CardHeaderWrapper = styled.div<{
  isMobileOrPanel?: boolean
  isSidePanel?: boolean
}>`
  display: flex;
  flex-direction: column;
  justify-content: flex-start;
  align-items: flex-start;
  top: var(--layout-top-position);
  position: fixed;
  width: 100%;
  @media screen and (max-width: ${layoutSmallWidth}px) {
    left: unset;
    right: unset;
    align-items: center;
    padding: ${(p) => (p.isSidePanel ? '0px' : '0px 32px')};
  }
  @media screen and (max-width: ${layoutPanelWidth}px) {
    padding: 0px;
    z-index: ${(p) => (p.isMobileOrPanel ? 10 : 'unset')};
  }
`

export const CardHeader = styled.div<{
  shadowOpacity?: number
  backgroundOpacity?: number
  isMobileOrPanel?: boolean
  useDarkBackground?: boolean
  isSidePanel?: boolean
}>`
  --shadow-opacity: ${(p) =>
    p.shadowOpacity !== undefined ? p.shadowOpacity : 0};
  --background-opacity: ${(p) =>
    p.backgroundOpacity !== undefined ? p.backgroundOpacity : 0};
  // Needed to extract the rgb values from
  // leo.color.container.background since hex
  // does not work for this needed effect.
  --header-background: 255, 255, 255;
  @media (prefers-color-scheme: dark) {
    --header-background: 13, 15, 20;
  }
  --dark-background-color: rgba(
    var(--header-background),
    var(--background-opacity)
  );
  display: flex;
  background-color: ${(p) =>
    p.useDarkBackground
      ? 'var(--dark-background-color)'
      : leo.color.container.background};
  border-radius: ${(p) => (p.isMobileOrPanel ? '0px' : '24px 24px 0px 0px')};
  width: 100%;
  padding: ${(p) => (p.isMobileOrPanel ? '0px' : '0px 32px')};
  position: relative;
  max-width: ${(p) => (p.isSidePanel ? 'unset' : `${maxCardWidth}px`)};
  box-shadow: 0px 4px 13px -2px rgba(0, 0, 0, var(--shadow-opacity));
  @media screen and (max-width: ${layoutSmallWidth}px) {
    max-width: unset;
  }
`

export const CardHeaderShadow = styled(CardHeader)<{
  headerHeight: number
}>`
  height: ${(p) => p.headerHeight}px;
  box-shadow: 0px 1px 4px rgba(0, 0, 0, 0.07);
`

export const CardHeaderContentWrapper = styled(Row)`
  height: 100%;
`

export const StaticBackground = styled.div`
  position: fixed;
  top: 0px;
  bottom: 0px;
  left: 0px;
  right: 0px;
  background-color: ${leo.color.page.background};
`

export const BlockForHeight = styled.div`
  top: var(--layout-top-position);
  width: 1px;
  height: calc(${minCardHeight}px + 30px);
  display: flex;
  position: absolute;
  left: 0px;
`

export const FeatureRequestButtonWrapper = styled.div`
  display: flex;
  @media screen and (max-width: 1445px) {
    display: none;
  }
`

// Intrinsic size of the portfolio line art. Covering a wider panel upscales
// this bitmap and the dots turn blocky, so it is never drawn larger than this.
const portfolioBackgroundWidth = 393
const portfolioBackgroundHeight = 655

export const PortfolioBackgroundWatermark = styled.div`
  position: absolute;
  top: 0px;
  left: 0px;
  width: 100%;
  height: 100%;
  overflow: hidden;
  pointer-events: none;

  &::before {
    content: '';
    position: absolute;
    top: 0px;
    left: 50%;
    width: min(100%, ${portfolioBackgroundWidth}px);
    aspect-ratio: ${portfolioBackgroundWidth} / ${portfolioBackgroundHeight};
    transform: translateX(-50%);
    background-image: url(${LinesLight});
    background-repeat: no-repeat;
    background-position: center;
    background-size: 100% 100%;
    @media (prefers-color-scheme: dark) {
      background-image: url(${LinesDark});
    }
  }

  @media screen and (min-width: ${portfolioBackgroundWidth + 1}px) {
    &::before {
      -webkit-mask-image: linear-gradient(
        to right,
        transparent 0%,
        #000 16%,
        #000 84%,
        transparent 100%
      );
      mask-image: linear-gradient(
        to right,
        transparent 0%,
        #000 16%,
        #000 84%,
        transparent 100%
      );
    }
  }
`

export const ConnectionBackgroundColor = styled.div`
  width: 100%;
  height: 100%;
  background-color: ${leo.color.container.highlight};
`

export const ConnectionBackgroundWatermark = styled.div`
  width: 100%;
  height: 200px;
  background-image: url(${ConnectionDotsBackground});
  background-repeat: no-repeat;
  background-size: cover;
  background-position: center;
  position: absolute;
  top: 0px;
  left: 0px;
  @media (prefers-color-scheme: dark) {
    opacity: 0.6;
  }
`
