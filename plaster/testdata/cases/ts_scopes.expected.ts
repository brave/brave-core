// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {sendWithPromise, addWebUiListener} from 'chrome://resources/js/cr.js';
import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';
import {loadTimeData} from 'chrome://resources/js/load_time_data.js';

export interface Prefs {
  bookmarksSynced: boolean;
  tabsSynced: boolean;
  aiChatSynced: boolean;
  passphraseTime?: string;
}

export enum SelectableType {
  BOOKMARKS = 0,
  TABS = 1,
  AI_CHAT = 2
}

export const synced: string[] = [
  'bookmarksSynced',
  'tabsSynced',
  'aiChatSynced',
];

export function getPrefs(): Prefs {
  return {
    bookmarksSynced: true,
    tabsSynced: true,
    aiChatSynced: true,
  };
}

export class SyncControlsElement extends CrLitElement {
  static override get properties() {
    return {
      syncPrefs: {type: Object},
      aiChatEnabled_: {type: Boolean},
    };
  }

  protected accessor syncPrefs: Prefs|undefined;

  protected accessor aiChatEnabled_: boolean = false;

  /** Starts listening once attached. */
  override connectedCallback() {
    super.connectedCallback();
    const options = {passive: false};
    this.addEventListener('change', this.onChange_, options);
    if (loadTimeData.getBoolean('isBraveGuest')) {
      return;
    }
  }

  protected disabled_(managed: boolean): boolean {
    if (!this.syncPrefs) {
      return true;
    }
    return managed;
  }

  private onChange_() {}
}
