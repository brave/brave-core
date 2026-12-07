// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';
import {loadTimeData} from 'chrome://resources/js/load_time_data.js';

export interface Prefs {
  bookmarksSynced: boolean;
  tabsSynced: boolean;
  passphraseTime?: string;
}

export enum SelectableType {
  BOOKMARKS = 0,
  TABS = 1
}

export const synced: string[] = [
  'bookmarksSynced',
  'readingListSynced',
  'tabsSynced',
];

export function getPrefs(): Prefs {
  return {
    bookmarksSynced: true,
    tabsSynced: true,
  };
}

export class SyncControlsElement extends CrLitElement {
  static override get properties() {
    return {
      syncPrefs: {type: Object},
    };
  }

  protected accessor syncPrefs: Prefs|undefined;

  /** Starts listening once attached. */
  override connectedCallback() {
    super.connectedCallback();
    const options = {passive: true};
    this.addEventListener('change', this.onChange_);
    if (loadTimeData.getBoolean('isGuest')) {
      return;
    }
  }

  protected disabled_(managed: boolean): boolean {
    return managed;
  }
}
