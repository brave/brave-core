// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveContentPageIndexElement} from './content_page_index.js'

export function getHtml(this: SettingsBraveContentPageIndexElement) {
  return html`<!--_html_template_start_-->
<cr-view-manager id="viewManager" class="cr-centered-card-container"
    ?show-all="${this.shouldShowAll}">
  <settings-brave-content-content slot="view" id="parent">
  </settings-brave-content-content>

  ${this.showPage_(this.pageVisibility_.containers) ? html`
    <settings-brave-content-containers
      id="containers"
      slot="view">
    </settings-brave-content-containers>
  ` : nothing}

  ${this.showPage_(this.pageVisibility_.trafficControl) ? html`
    <settings-brave-content-traffic-control
      id="trafficControl"
      slot="view">
    </settings-brave-content-traffic-control>
  ` : nothing}

  ${this.showPage_(this.pageVisibility_.playlist) ? html`
    <settings-brave-content-playlist
      id="playlist"
      slot="view">
    </settings-brave-content-playlist>
  ` : nothing}

  <if expr="enable_speedreader">
    ${this.showPage_(this.pageVisibility_.speedreader) ? html`
      <settings-brave-content-speedreader
        id="speedreader"
        slot="view">
      </settings-brave-content-speedreader>
    ` : nothing}
  </if>

  <settings-appearance-fonts-page slot="view" id="fonts"
      data-parent-view-id="parent">
  </settings-appearance-fonts-page>
</cr-view-manager>
<!--_html_template_end_-->`
}
