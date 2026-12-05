// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {sendWithPromise} from 'chrome://resources/js/cr.js';

export interface BraveVPNBrowserProxy {
  isWireguardServiceInstalled(): Promise<boolean>;
  isBraveVpnConnected(): Promise<boolean>;
  showInSystemTray(): Promise<boolean>;
  setShowInSystemTray: (value: boolean) => void
}

export class BraveVPNBrowserProxyImpl implements BraveVPNBrowserProxy {
  isWireguardServiceInstalled () {
    return sendWithPromise<boolean>('isWireguardServiceInstalled');
  }

  isBraveVpnConnected () {
    return sendWithPromise<boolean>('isBraveVpnConnected');
  }

  showInSystemTray () {
    return sendWithPromise<boolean>('showInSystemTray');
  }

  setShowInSystemTray (value: boolean) {
    chrome.send('setShowInSystemTray', [value])
  }

  static setInstance(obj: BraveVPNBrowserProxy) {

    instance = obj

  }


  static getInstance(): BraveVPNBrowserProxy {
    return instance || (instance = new BraveVPNBrowserProxyImpl())
  }
}

let instance: BraveVPNBrowserProxy|null = null
