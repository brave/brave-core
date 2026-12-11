// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { loadTimeData } from '$web-common/loadTimeData'
import { getPageHandler } from './page_handler'

export function openTab(url: string) {
  // iOS WebUI can't open external URLs, so the browser opens the tab.
  if (loadTimeData.getBoolean('isIOS')) {
    getPageHandler().openTab({ url })
    return
  }
  window.open(url, '_blank', 'noopener')
}
