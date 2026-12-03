// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Installs dependencies before handing off to `sync.ts`, so `pnpm run sync`
// alone is enough on a checkout that has no `node_modules` yet. Kept
// dependency-free (Node builtins only), since it has to run before those
// dependencies exist.

import fs from 'node:fs'
import path from 'node:path'
import { spawnSync, type SpawnSyncReturns } from 'node:child_process'

const rootDir = path.resolve(import.meta.dirname, '..', '..', '..')
const nodeModulesDir = path.join(rootDir, 'node_modules')

function run(cmd: string, args: string[]): SpawnSyncReturns<Buffer> {
  // cmd.exe needs an explicit /c to run another command; spawnSync can't
  // look up .cmd shims (e.g. pnpm's) on Windows without it.
  const isWin32 = process.platform === 'win32'
  const [resolvedCmd, resolvedArgs] = isWin32
    ? ['cmd', ['/c', cmd, ...args]]
    : [cmd, args]
  return spawnSync(resolvedCmd, resolvedArgs, {
    cwd: rootDir,
    stdio: 'inherit',
  })
}

function install(): SpawnSyncReturns<Buffer> {
  return run('pnpm', ['install', '--frozen-lockfile', '--yes'])
}

let installResult = install()
if (installResult.status !== 0) {
  // A partial install left over from an interrupted run or a corrupted store
  // link can make `pnpm install` keep failing on its own. Clear
  // node_modules and retry once before giving up.
  console.error('pnpm install failed, removing node_modules and retrying...')
  fs.rmSync(nodeModulesDir, { recursive: true, force: true })
  installResult = install()
}

if (installResult.status !== 0) {
  process.exit(installResult.status ?? 1)
}

const syncResult = run(process.execPath, [
  path.join(rootDir, 'build', 'commands', 'scripts', 'sync.ts'),
  ...process.argv.slice(2),
])
process.exit(syncResult.status ?? 1)
