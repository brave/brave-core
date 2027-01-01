// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The picker card: the controls the user interacts with. On Chromium this is
// rendered in a `chrome-untrusted://element-picker` subframe sized to the card,
// so the card lays itself out in normal flow and fills its host. On iOS it
// shares the overlay's shadow root and is pinned by
// `elementPickerCardShadowLayoutStyle` instead.

export const elementPickerCardStyle: string = /* CSS */ `
  :host {
    background: transparent;
    color: black;
    font: 14px 'Inter Variable', 'Inter', sans-serif;
    margin: 0;
    --text-color: #1b1b1f;
    --dynamic-bg-color: color-mix(in srgb, var(--dynamic-color-rgb), var(--text-color) 10%);
    --dynamic-secondary-btn-bg-color: color-mix(in srgb, var(--dynamic-color-rgb), var(--text-color) 3%);

    --primary: #3E37D4;
    --title-bar: #f0f0f4;
    --block-btn-bg-disabled: #46464a33;
    --block-btn-color-disabled: #21272a80;
    --button-text: white;
    --text-area-bg-color: white;
  }

  @media (prefers-color-scheme: dark) {
    :host {
      --text-color: #e3e3e8;

      --primary: #C1C4FF;
      --title-bar: #303034;
      --block-btn-bg-disabled: #ebeef033;
      --block-btn-color-disabled: #ebeef080;
      --button-text: #251491;
      --text-area-bg-color: var(--dynamic-bg-color);
    }
  }

  #rules-box {
    height: 8em;
    margin-bottom: 5px;
    background-color: #fff;
    border-radius: .1em;
    display: none;
  }

  .desktop.minimized>#rules-box {
    display: none !important;
  }

  #rules-box>textarea {
    box-sizing: border-box;
    height: 100%;
    width: 100%;
    resize: none;
    border: none;
    padding: 5px;
    overflow: auto;
    overflow-wrap: break-word;
    background-color: var(--text-area-bg-color);
    color: var(--text-color);
  }

  #main-section {
    /* Anchors \`.card-header\`. The shadow layout re-positions this to fixed. */
    position: relative;
    background-color: var(--theme-background-color);
    border-radius: 16px;
    color-scheme: light only;
    width: 100%;
    box-sizing: border-box;
    padding-top: 56px;
    padding-right: 16px;
    padding-left: 16px;
    opacity: 1;
    height: auto;
  }

  /* Centres the expand icon. Also keeps the icon's spacing from collapsing out
     of the card, which would push it past the bottom of its frame: unlike the
     expanded card, this one has no padding to stop that. */
  #main-section.minimized {
    display: flex;
    align-items: center;
    justify-content: center;
  }

  #main-section.minimized.desktop {
    width: 56px;
    padding: 0px;
    height: 56px;
    min-width: auto;
    border-radius: 12px;
    background-color: var(--primary);
  }

  #main-section.minimized:not(.desktop) {
    width: 30px;
    padding: 0px;
    height: 30px;
    border-radius: 28px;
    background-color: var(--dynamic-color-rgb);
  }

  #main-section.minimized .card-header {
    display: none;
  }

  #main-section.minimized .minimized-icon {
    display: block;
    height: 18px;
    width: 18px;
    cursor: pointer;
    position: static;
  }

  #main-section.minimized .minimized-icon path {
    fill: var(--primary);
  }

  #main-section.minimized.desktop .minimized-icon {
    height: 25px;
    width: 25px;
  }

  #main-section.minimized.desktop .minimized-icon path {
    fill: var(--dynamic-color-rgb);
  }

  #main-section.minimized #slider-container,
  #main-section.minimized #buttons {
    display: none;
  }

  /* The card is sized to its own content, so it cannot answer
     \`@media (orientation: ...)\` for the page. The embedder sets these. */
  #main-section:not(.desktop):not(.minimized).portrait {
    border-radius: 28px 28px 0 0;
    padding-top: 41px;
    border: none;
  }

  #main-section:not(.desktop):not(.minimized).landscape {
    padding-top: 36px;
  }

  .card-header {
    position: absolute;
    top: 0;
    left: 0;
    width: 100%;
    height: 28px;
    display: flex;
    justify-content: center;
    align-items: center;
    border-radius: 16px 16px 0 0;
  }

  .desktop .card-header {
    height: 48px;
    justify-content: right;
    background-color: var(--dynamic-bg-color);
    color: var(--text-color);
  }

  .collapse-button {
    width: 30px;
    height: 30px;
    background-color: var(--dynamic-color-rgb);
    border-radius: 15px;
    margin-bottom: 28px;
    border: 1px solid var(--primary);
  }

  .desktop .collapse-button {
      display: none;
  }

  #title {
    display: none;
  }

  .desktop #title {
    display: block;
    flex-grow: 1;
    text-align: left;
    padding-left: 16px;
    padding-right: 16px;
    font-size: 16px;
    font-weight: 400;
    color: var(--text-color);
  }

  .desktop #btn-quit,
  .minimize-dlg-btn,
  .close-dlg-btn {
    display: none;
  }

  .desktop .minimize-dlg-btn,
  .desktop .close-dlg-btn {
    display: block;
  }

  .title-control-btn svg {
    width: 25px;
    height: 25px;
    margin-right: 20px;
    cursor: pointer;
    position: unset;
  }

  .minimized-icon {
    display: none;
  }

  #main-section input {
    width: calc(100% - 4px);
  }

  #buttons {
    display: flex;
    justify-content: space-between;
    flex-direction: column;
  }

  .buttons-line {
    display: flex;
    justify-content: space-between;
    flex-direction: row;
    padding-bottom: 16px;
  }

  .button {
    min-height: 36px;
    justify-content: center;
    align-items: center;
    border-radius: 16px;
    font-size: 12px;
    font-weight: 600;
    flex-grow: 1;
    border-width: 0px;
    margin: 3px;
  }

  .block-button {
    background-color: var(--primary);
    color: var(--button-text);
  }

  .block-button.disabled {
    background: var(--block-btn-bg-disabled);
    color: var(--block-btn-color-disabled);
  }

  .secondary-button {
    background-color: var(--dynamic-secondary-btn-bg-color);
    cursor: pointer;
    padding: 4px 6px;
    flex-grow: 1;
    border-width: 0px;
    color: var(--primary);
  }

  .secondary-button-bordered {
    border-width: 1px;
    border-color: #4036d3;
  }

  .collapse-button svg {
    position: static;
  }
  .collapse-button svg path{
    fill: var(--primary);
  }

  #slider-container {
    padding-bottom: 10px;
    padding-top: 10px;
    padding-left: 4px;
    padding-right: 6px;
  }

  input[type="range"] {
    appearance: none;
    width: 100%;
    height: 10px;
    background: transparent;
    margin: 10px 0;
    cursor: pointer;
  }

  input[type="range"]::-webkit-slider-runnable-track {
    width: 100%;
    height: 10px;
    border-radius: 5px;
    transition: background-image 0.2s ease-in-out;
    background-image:
        linear-gradient(to right,
            transparent calc(100%/3 - 1px), var(--theme-background-color) calc(100%/3 - 1px), var(--theme-background-color) calc(100%/3 + 1px), transparent calc(100%/3 + 1px),
            transparent calc(200%/3 - 1px), var(--theme-background-color) calc(200%/3 - 1px), var(--theme-background-color) calc(200%/3 + 1px), transparent calc(200%/3 + 1px)
        ),
        linear-gradient(to right, var(--primary) 0%, var(--primary) var(--value, 0%), transparent var(--value, 0%), transparent 100%);
    background-size: 100% 100%, 100% 100%;
    background-position: center, center;
    background-repeat: no-repeat, no-repeat;
    background-color: var(--dynamic-bg-color);
  }

  input[type="range"]::-webkit-slider-thumb {
    -webkit-appearance: none;
    border: 2px solid var(--primary);
    height: 24px;
    width: 24px;
    border-radius: 50%;
    background: var(--primary);
    margin-top: -7px;
    box-shadow: 0 2px 5px rgba(0, 0, 0, 0.2);
    transition: background 0.2s ease-in-out, border-color 0.2s ease-in-out;
  }
`

// Pins the card to the bottom of the viewport. Only needed when the card
// shares the full-viewport overlay's shadow root; the Chromium card gets its
// box from the subframe it is rendered in.
export const elementPickerCardShadowLayoutStyle: string = /* CSS */ `
  #main-section {
    position: fixed;
    bottom: 4px;
    left: unset;
    right: 4px;
    width: min(360px, calc(100vw - 32px));
  }

  #main-section.minimized:not(.desktop) {
    margin-inline: auto;
    margin-bottom: 24px;
    margin-right: 24px;
  }

  @media (orientation: portrait) {
    #main-section:not(.desktop) {
      bottom: 0;
      right: 0;
      left: 0;
      border-radius: 28px 28px 0 0;
      padding-top: 41px;
      border: none;
      width: 100%;
    }
  }

  @media (orientation: landscape) {
    #main-section:not(.desktop) {
      padding-top: 36px;
    }
  }
`

// Reserves room above the card for the collapse handle.
export const elementPickerCardFrameLayoutStyle: string = /* CSS */ `
  #main-section:not(.desktop):not(.minimized) {
    margin-top: 16px;
  }
`

export const elementPickerCardMarkup: string = /* HTML */ `
<section id="main-section">
  <div id="card-header" class="card-header">
    <div id="title">Block Element</div>
    <div class="collapse-button">
      <svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 36 36" fill="none">
        <path fill="currentColor" fill-rule="evenodd" d="M18.4714 20.7634C18.2111 21.0237 17.7889 21.0237 17.5286 20.7634L12.9453 16.1801C12.6849 15.9197 12.6849 15.4976 12.9453 15.2373C13.2056 14.9769 13.6277 14.9769 13.8881 15.2373L18 19.3492L22.1119 15.2373C22.3723 14.9769 22.7944 14.9769 23.0547 15.2373C23.3151 15.4976 23.3151 15.9197 23.0547 16.1801L18.4714 20.7634Z">
      </svg>
    </div>
    <div id="minimize-dlg-btn" class="title-control-btn minimize-dlg-btn">
      <svg xmlns="http://www.w3.org/2000/svg" fill="none" viewBox="0 0 24 24">
        <path fill="currentColor" fill-rule="evenodd"
          d="M10.566 11.357a.8.8 0 0 0 .8-.8V5.12a.8.8 0 0 0-1.6 0v3.515l-5.4-5.4a.8.8 0 0 0-1.132 1.13l5.392 5.392H5.18a.8.8 0 0 0 0 1.6zm2.868 1.286a.8.8 0 0 0-.8.8v5.437a.8.8 0 1 0 1.6 0v-3.515l5.4 5.4a.8.8 0 0 0 1.132-1.13l-5.392-5.392h3.446a.8.8 0 0 0 0-1.6z"
          clip-rule="evenodd">
        </path>
      </svg>
    </div>
    <div id="close-btn" class="title-control-btn close-dlg-btn">
      <svg xmlns="http://www.w3.org/2000/svg" fill="none" viewBox="0 0 24 24">
        <path fill="currentColor"
          d="M5.287 5.287a.85.85 0 0 0 0 1.202L10.797 12l-5.51 5.511a.85.85 0 0 0 1.202 1.202L12 13.203l5.51 5.51a.85.85 0 0 0 1.202-1.203L13.202 12l5.51-5.51a.85.85 0 0 0-1.202-1.202L12 10.798 6.489 5.287a.85.85 0 0 0-1.202 0">
        </path>
      </svg>
    </div>
  </div>
  <div id="rules-box">
    <textarea></textarea>
  </div>
  <div>
    <div id="slider-container">
      <input id="custom-slider" class="slider" type="range" min="1" max="4" value="4">
    </div>
    <div id="buttons">
      <div class="buttons-line">
        <button id="btn-create" class="button block-button disabled">Select element you want to
          block</button>
      </div>
      <div class="buttons-line">
        <button id="btn-quit"
          class="button secondary-button disabled secondary-button-bordered">Cancel</button>
        <button id="btn-manage" class="button secondary-button disabled">Manage filters</button>
        <button id="btn-show-rules-box" class="button secondary-button disabled">Show rules</button>
      </div>
    </div>
  </div>
  <div id="desktop-min-icon-container">
    <svg xmlns="http://www.w3.org/2000/svg" class="minimized-icon" fill="none" viewBox="0 0 24 24">
      <path fill="currentColor" fill-rule="evenodd"
        d="M4.8 4a.8.8 0 0 0-.8.8v5.437a.8.8 0 0 0 1.6 0V6.722l4.4 4.4a.8.8 0 1 0 1.132-1.13L6.74 5.6h3.446a.8.8 0 0 0 0-1.6zm14.4 16a.8.8 0 0 0 .8-.8v-5.437a.8.8 0 0 0-1.6 0v3.515l-4.4-4.4a.8.8 0 1 0-1.132 1.13L17.26 18.4h-3.446a.8.8 0 0 0 0 1.6z"
        clip-rule="evenodd">
      </path>
    </svg>
  </div>
</section>
`
