// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {
  RecapUIHandler,
  RecapUIHandlerRemote,
} from 'gen/brave/components/brave_recap/common/brave_recap.mojom.m.js'

let pageHandler: RecapUIHandlerRemote | undefined

export function getPageHandler() {
  pageHandler ??= RecapUIHandler.getRemote()
  return pageHandler
}
