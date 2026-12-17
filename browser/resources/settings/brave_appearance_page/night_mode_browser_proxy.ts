// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {
  NightModeSettingsHandler,
  NightModeSettingsHandlerRemote,
  NightModeSettingsUICallbackRouter,
} from '../night_mode_settings.mojom-webui.js'

let instance: NightModeBrowserProxy | null = null

export class NightModeBrowserProxy {
  handler: NightModeSettingsHandlerRemote
  callbackRouter: NightModeSettingsUICallbackRouter

  private constructor(
    handler: NightModeSettingsHandlerRemote,
    callbackRouter: NightModeSettingsUICallbackRouter,
  ) {
    this.handler = handler
    this.callbackRouter = callbackRouter
  }

  static getInstance(): NightModeBrowserProxy {
    if (!instance) {
      const handler = NightModeSettingsHandler.getRemote()
      const callbackRouter = new NightModeSettingsUICallbackRouter()
      handler.bindUI(callbackRouter.$.bindNewPipeAndPassRemote())
      instance = new NightModeBrowserProxy(handler, callbackRouter)
    }
    return instance
  }
}
