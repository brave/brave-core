// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Where a workspace's files are displayed from: the `view.` sibling of the
// workspace's origin, which the browser serves from the workspace's origin
// private file system.

import { splitPath } from './file_ops'

const kScheme = 'chrome-untrusted://'

// The URL the file at |path| in the workspace on |origin| is served from, e.g.
// 'docs/a b.html' in chrome-untrusted://<uuid>.leo-workspace ->
// chrome-untrusted://view.<uuid>.leo-workspace/docs/a%20b.html. The path is
// split as the file tools split it, so the URL names the file they wrote, and
// each segment is escaped so that a name containing e.g. a space, '#' or '?'
// reaches the browser intact. Throws for a path that would escape the
// workspace. Returns '' for an origin that isn't chrome-untrusted, which must
// never be trusted.
export function workspaceFileUrl(origin: string, path: string): string {
  if (!origin.startsWith(kScheme)) {
    return ''
  }
  const filesOrigin = origin.replace(kScheme, `${kScheme}view.`)
  return `${filesOrigin}/${splitPath(path).map(encodeURIComponent).join('/')}`
}
