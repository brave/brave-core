/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { configureStore } from '@reduxjs/toolkit'

// handlers
import { listenerMiddleware } from '../common/async/listenerMiddleware'
import '../common/async/handlers' // registers common listeners
import './async/wallet_panel_async_handler' // registers panel listeners

// api
import getWalletPanelApiProxy from './wallet_panel_api_proxy'

// reducers
import { walletApi } from '../common/slices/api.slice'
import walletReducer from '../common/slices/wallet.slice'
import pageReducer from '../page/reducers/page_reducer'
import accountsTabReducer from '../page/reducers/accounts-tab-reducer'
import { panelReducer } from './slices/panel.slice'
import { PanelActions } from './actions'
import { uiReducer, defaultUIState } from '../common/slices/ui.slice'

// utils
import {
  makeJsonRpcServiceObserver,
  makeKeyringServiceObserver,
  makeTxServiceObserver,
  makeBraveWalletServiceObserver,
  makeBraveWalletServiceTokenObserver,
  makePanelHandlerObserver,
} from '../common/wallet_api_proxy_observers'
import { resolveIsSidePanel } from '../utils/is_side_panel'

const store = configureStore({
  reducer: {
    panel: panelReducer,
    page: pageReducer,
    accountsTab: accountsTabReducer,
    wallet: walletReducer,
    ui: uiReducer,
    [walletApi.reducerPath]: walletApi.reducer,
  },
  preloadedState: {
    ui: {
      ...defaultUIState,
      isPanel: true,
      // Bubble and side panel share the same WebUI host. Side panel boots with
      // ?isSidePanel=true; persist via sessionStorage so SPA navigations and
      // walletReset reloads do not drop the marker.
      isSidePanel: resolveIsSidePanel(),
    },
  },
  middleware: (getDefaultMiddleware) =>
    getDefaultMiddleware({
      serializableCheck: false,
    }).concat(listenerMiddleware.middleware, walletApi.middleware),
})

export type RootStoreState = ReturnType<typeof store.getState>

const proxy = getWalletPanelApiProxy()
proxy.addJsonRpcServiceObserver(makeJsonRpcServiceObserver(store))
proxy.addKeyringServiceObserver(makeKeyringServiceObserver(store))
proxy.addTxServiceObserver(makeTxServiceObserver(store))
proxy.addBraveWalletServiceObserver(makeBraveWalletServiceObserver(store))
proxy.panelHandler.addObserver(
  makePanelHandlerObserver(store).$.bindNewPipeAndPassRemote(),
)
proxy.panelHandler.getOccluded().then(({ occluded }) => {
  store.dispatch(PanelActions.occlusionLoaded(occluded))
})
proxy.addBraveWalletServiceTokenObserver(
  makeBraveWalletServiceTokenObserver(store),
)

export const walletPanelApiProxy = proxy

export default store
