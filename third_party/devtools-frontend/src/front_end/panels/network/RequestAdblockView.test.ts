/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { assert } from 'chai'
import { it } from 'mocha'

import * as SDK from '../../core/sdk/sdk.js'
import * as Protocol from '../../generated/protocol.js'
import { renderElementIntoDOM } from '../../testing/DOMHelpers.js'
import { describeWithEnvironment } from '../../testing/EnvironmentHelpers.js'
import { createTarget } from '../../testing/TargetHelpers.js'
import * as UI from '../../ui/legacy/legacy.js'

import { RequestAdblockView } from './RequestAdblockView.js'

interface AdblockDispatcher {
  requestAdblockInfoReceived(params: {
    requestId: string
    info?: object
  }): void
}

const REQUEST_ID = 'adblock-request' as Protocol.Network.RequestId
const REQUEST_URL = 'https://ads.example/ad.js'

const BLOCKED_INFO = {
  requestUrl: REQUEST_URL,
  checkedUrl: REQUEST_URL,
  sourceHost: 'site.example',
  aggressive: false,
  blocked: true,
  didMatchImportantRule: false,
  didMatchRule: true,
  didMatchException: false,
  hasMockData: false,
  filter: {
    rawLine: '||ads.example^',
    sourceIndex: 0,
    lineNumber: 3,
    sourceTitle: 'Test list'
  }
}

async function startRequest(): Promise<{
  request: SDK.NetworkRequest.NetworkRequest
  dispatcher: SDK.NetworkManager.NetworkDispatcher & AdblockDispatcher
}> {
  const manager = createTarget().model(SDK.NetworkManager.NetworkManager)!
  const started = manager.once(SDK.NetworkManager.Events.RequestStarted)
  manager.dispatcher.requestWillBeSent({
    requestId: REQUEST_ID,
    loaderId: 'loader' as Protocol.Network.LoaderId,
    documentURL: 'https://site.example/',
    request: { url: REQUEST_URL, method: 'GET', headers: {} },
    timestamp: 1,
    wallTime: 1,
    initiator: { type: Protocol.Network.InitiatorType.Other },
    type: Protocol.Network.ResourceType.Script
  } as Protocol.Network.RequestWillBeSentEvent)
  const { request } = await started
  return {
    request,
    dispatcher: manager.dispatcher as SDK.NetworkManager.NetworkDispatcher &
      AdblockDispatcher
  }
}

async function renderView(
  request: SDK.NetworkRequest.NetworkRequest
): Promise<RequestAdblockView> {
  const view = renderElementIntoDOM(new RequestAdblockView())
  view.request = request
  await UI.Widget.Widget.allUpdatesComplete
  return view
}

function reportText(view: RequestAdblockView): string {
  const report = view.contentElement.querySelector('devtools-report')
  return (report?.textContent ?? '').replace(/\s+/g, ' ').trim()
}

describeWithEnvironment('RequestAdblockView', () => {
  it('renders the verdict, matched filter and request', async () => {
    const { request, dispatcher } = await startRequest()
    dispatcher.requestAdblockInfoReceived({
      requestId: REQUEST_ID,
      info: BLOCKED_INFO
    })

    const view = await renderView(request)
    const text = reportText(view)

    assert.include(text, 'Verdict Blocked')
    assert.include(text, 'Blocking mode Standard')
    assert.include(
      text,
      'Matched filter Rule ||ads.example^ Filter list Test list (source ID 0) ' +
        'Line 3'
    )
    assert.notInclude(text, 'Matched exception')
    assert.include(text, `Request URL ${REQUEST_URL}`)
    assert.include(text, 'Initiator host site.example')
    assert.notInclude(text, 'Checked URL')
  })

  it('asks for debug mode when a rule matched without rule text', async () => {
    const { request, dispatcher } = await startRequest()
    dispatcher.requestAdblockInfoReceived({
      requestId: REQUEST_ID,
      info: { ...BLOCKED_INFO, filter: undefined }
    })

    const view = await renderView(request)
    const text = reportText(view)

    assert.include(text, 'Verdict Blocked')
    assert.include(text, 'Matched rule Turn on Debug mode')
    assert.notInclude(text, 'Matched filter')
  })

  it('renders an empty state for a request without Adblock info', async () => {
    const { request } = await startRequest()

    const view = await renderView(request)

    assert.isNull(view.contentElement.querySelector('devtools-report'))
    assert.exists(view.contentElement.querySelector('devtools-widget'))
  })

  it('refreshes when its request finishes loading', async () => {
    const { request, dispatcher } = await startRequest()
    const view = await renderView(request)
    dispatcher.requestAdblockInfoReceived({
      requestId: REQUEST_ID,
      info: BLOCKED_INFO
    })

    dispatcher.loadingFinished({
      requestId: REQUEST_ID,
      timestamp: 2,
      encodedDataLength: 0
    } as Protocol.Network.LoadingFinishedEvent)
    await UI.Widget.Widget.allUpdatesComplete

    assert.include(reportText(view), 'Verdict Blocked')
  })
})
