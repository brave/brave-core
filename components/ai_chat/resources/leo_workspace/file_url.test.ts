// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { workspaceFileUrl } from './file_url'

const kWorkspaceOrigin = 'chrome-untrusted://a-uuid.leo-workspace'
const kFilesOrigin = 'chrome-untrusted://view.a-uuid.leo-workspace'

describe('workspaceFileUrl', () => {
  it('serves the file from the `view.` sibling of the workspace origin', () => {
    expect(workspaceFileUrl(kWorkspaceOrigin, 'a.txt')).toBe(
      `${kFilesOrigin}/a.txt`,
    )
  })

  it('escapes each segment of the path', () => {
    expect(workspaceFileUrl(kWorkspaceOrigin, 'docs/my page#1?.html')).toBe(
      `${kFilesOrigin}/docs/my%20page%231%3F.html`,
    )
    expect(workspaceFileUrl(kWorkspaceOrigin, '100%/é.txt')).toBe(
      `${kFilesOrigin}/100%25/%C3%A9.txt`,
    )
  })

  it('splits the path as the file tools do', () => {
    expect(workspaceFileUrl(kWorkspaceOrigin, './docs//a.txt/')).toBe(
      `${kFilesOrigin}/docs/a.txt`,
    )
    expect(workspaceFileUrl(kWorkspaceOrigin, ' docs / a.txt ')).toBe(
      `${kFilesOrigin}/docs/a.txt`,
    )
    expect(() => workspaceFileUrl(kWorkspaceOrigin, 'a/../../b.txt')).toThrow(
      'path escapes the workspace root',
    )
  })

  it.each([
    ['null'],
    [''],
    ['not a url'],
    ['https://leo-workspace'],
    ['http://leo-workspace'],
    ['chrome://leo-workspace'],
  ])('returns empty for %p, which must not be trusted', (origin) => {
    expect(workspaceFileUrl(origin, 'a.txt')).toBe('')
  })
})
