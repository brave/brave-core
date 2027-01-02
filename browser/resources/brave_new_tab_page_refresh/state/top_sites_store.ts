/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { createStateStore, StateStore } from '$web-common/state_store'
import {
  TopSite,
  TopSitesListKind,
} from 'gen/brave/browser/ui/webui/brave_new_tab_page_refresh/brave_new_tab_page.mojom.m.js'
import { SponsoredSite } from 'gen/brave/components/ntp_background_images/browser/mojom/ntp_background_images.mojom.m.js'

export { SponsoredSite, TopSite, TopSitesListKind }

export const sponsoredSiteLearnMoreURL =
  'https://support.brave.app/hc/en-us/articles/47175807694989'

export interface TopSitesState {
  initialized: boolean

  maxCustomTopSites: number
  showSponsoredSites: boolean
  showTopSites: boolean
  topSitesListKind: TopSitesListKind
  sponsoredSites: SponsoredSite[]
  topSites: TopSite[]
  actions: TopSitesActions
}

export type TopSitesStore = StateStore<TopSitesState>

export function defaultTopSitesStore(): TopSitesStore {
  return createStateStore<TopSitesState>({
    initialized: false,
    maxCustomTopSites: 48,
    showSponsoredSites: true,
    showTopSites: true,
    topSitesListKind: TopSitesListKind.kMostVisited,
    sponsoredSites: [],
    topSites: [],
    actions: {
      setShowSponsoredSites(showSponsoredSites) {},
      setShowTopSites(showTopSites) {},
      setTopSitesListKind(listKind) {},
      addTopSite(url, title) {},
      updateTopSite(currentURL, newURL, title) {},
      removeTopSite(url) {},
      undoRemoveTopSite() {},
      setTopSitePosition(url, pos) {},
      recordTopSiteClick() {},
    },
  })
}

export interface TopSitesActions {
  setShowSponsoredSites: (showSponsoredSites: boolean) => void
  setShowTopSites: (showTopSites: boolean) => void
  setTopSitesListKind: (listKind: TopSitesListKind) => void
  addTopSite: (url: string, title: string) => void
  updateTopSite: (currentURL: string, newURL: string, title: string) => void
  removeTopSite: (url: string) => void
  undoRemoveTopSite: () => void
  setTopSitePosition: (url: string, pos: number) => void
  recordTopSiteClick: () => void
}
