/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import fs from 'fs'
import path from 'path'

import config from '../lib/config.ts'
import util from '../lib/util.ts'
import branding from '../lib/branding.js'
import { getBuildArgs } from '../lib/buildArgs.ts'
import { program } from '../lib/program.ts'

program
  .description('Build the brave:audit_deps target in its own build directory')
  .allowUnknownOption()
  .allowExcessArguments()
  .action(() => {
    let options = config.defaultOptions
    options.continueOnFail = false
    const outputDir = config.outputDir + '_audit'

    branding.update()
    const args = getBuildArgs(config)
    if (process.argv.includes('--audit_dev_deps')) {
      args.audit_dev_deps = true
    }
    util.runGnGen(outputDir, args, [], options)

    // The audit_deps GN action declares no inputs, so once its output
    // exists ninja considers it up to date and never re-runs the audit.
    // Remove the stale output so every invocation actually audits.
    fs.rmSync(path.join(outputDir, 'gen', 'brave', 'audit_deps.json'), {
      force: true,
    })

    let ninjaOpts = [
      '-C',
      outputDir,
      'brave:audit_deps',
      ...config.extraNinjaOpts,
    ]
    util.run('autoninja', ninjaOpts, options)
  })
  .parse()
