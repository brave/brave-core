// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Runs the test suites of an isolate archive. See
// build/isolate/README.md in brave-core.
//
// Usage: node run.mts [--manifest <manifest.json>] [--suite <name>] [--] [extra test args...]

import path from 'node:path'
import process from 'node:process'
import { parseRunnerArgs } from './runner/args.ts'
import { readManifest, MANIFEST_FILE_NAME } from './runner/manifest.ts'
import { runIsolate } from './runner/runner.ts'

try {
  const args = parseRunnerArgs(process.argv.slice(2))
  const manifestFile =
    args.manifestFile ?? path.join(import.meta.dirname, MANIFEST_FILE_NAME)
  process.exitCode = runIsolate({
    manifest: readManifest(manifestFile),
    suite: args.suite,
    extraArgs: args.extraArgs,
    env: process.env,
  })
} catch (error) {
  console.error(error instanceof Error ? error.message : String(error))
  process.exitCode = 1
}
