// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { loadTimeData } from '$web-common/loadTimeData'
import { openTab } from './open_tab'

const mockPageHandlerOpenTab = jest.fn()
jest.mock('./page_handler', () => ({
  getPageHandler: () => ({ openTab: mockPageHandlerOpenTab }),
}))

const URL = 'https://x.com/intent/post?text=hi'

describe('openTab', () => {
  let open: jest.SpyInstance

  beforeEach(() => {
    mockPageHandlerOpenTab.mockClear()
    open = jest.spyOn(window, 'open').mockImplementation(() => null)
  })

  afterEach(() => {
    jest.restoreAllMocks()
  })

  it('asks the browser to open the tab on iOS', () => {
    jest.spyOn(loadTimeData, 'getBoolean').mockReturnValue(true)
    openTab(URL)
    expect(mockPageHandlerOpenTab).toHaveBeenCalledWith({ url: URL })
    expect(open).not.toHaveBeenCalled()
  })

  it('opens a new window elsewhere', () => {
    jest.spyOn(loadTimeData, 'getBoolean').mockReturnValue(false)
    openTab(URL)
    expect(open).toHaveBeenCalledWith(URL, '_blank', 'noopener')
    expect(mockPageHandlerOpenTab).not.toHaveBeenCalled()
  })
})
