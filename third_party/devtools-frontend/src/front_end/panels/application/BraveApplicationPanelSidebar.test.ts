/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { assert } from 'chai'
import { beforeEach, it } from 'mocha'
import sinon from 'sinon'

import * as SDK from '../../core/sdk/sdk.js'
import {
  createTarget,
  describeWithEnvironment,
} from '../../testing/EnvironmentHelpers.js'
import { MockCDPConnection } from '../../testing/MockCDPConnection.js'
import { mockResourceTree } from '../../testing/ResourceTreeHelpers.js'
import * as UI from '../../ui/legacy/legacy.js'

import * as Application from './application.js'

describeWithEnvironment('BraveApplicationPanelSidebar', () => {
  beforeEach(() => {
    SDK.ChildTargetManager.ChildTargetManager.install()
    const connection = new MockCDPConnection()
    mockResourceTree(connection)
    const tabTarget = createTarget({ type: SDK.Target.Type.TAB, connection })
    const target = createTarget({ parentTarget: tabTarget })
    SDK.TargetManager.TargetManager.instance().setScopeTarget(target)
    sinon.stub(UI.ViewManager.ViewManager.instance(), 'showView').resolves()
  })

  it('leaves out the entries of features Brave disables', async () => {
    Application.ResourcesPanel.ResourcesPanel.instance({ forceNew: true })
    const sidebar =
      await Application.ResourcesPanel.ResourcesPanel.showAndGetSidebar()
    await new Promise((resolve) => setTimeout(resolve, 0))

    assert.exists(sidebar.cookieListTreeElement.treeOutline)
    assert.exists(sidebar.notificationsTreeElement.treeOutline)
    assert.notExists(sidebar.trustTokensTreeElement.treeOutline)
    assert.notExists(sidebar.backgroundFetchTreeElement.treeOutline)
    assert.notExists(sidebar.backgroundSyncTreeElement.treeOutline)
    assert.notExists(sidebar.periodicBackgroundSyncTreeElement.treeOutline)
  })
})
