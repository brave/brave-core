// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import ActionGuard from './actionGuard.js'
import config from './config.ts'
import { isCI } from './ciDetect.ts'
import fs from 'node:fs'
import path from 'node:path'
import * as Log from './log.ts'
import util from './util.ts'

// The .disable_auto_update file in the depot_tools directory, regardless of
// its content, disables auto-updates. If a specific depot_tools reference is
// enforced, we use this file for two purposes: 1) disable auto-updates; 2)
// store the enforced reference. Note: The presence of this file also prevents
// the auto-bootstrapping of CIPD (Chrome Infrastructure Package Deployment),
// Python, and other dependencies.
function disableAutoUpdateFilePath() {
  return path.join(config.depotToolsDir, '.disable_auto_update')
}

function isDepotToolsRefValid(ref) {
  // Only support git revision enforcement, because tags and branches may
  // require fetch and checkout on each sync which we don't really want to do.
  return /^[a-f0-9]{40}$/.test(ref)
}

// Reads the enforced depot_tools ref from .disable_auto_update file. If the
// file does not exist or the ref is not valid, returns null.
function readEnforcedDepotToolsRef() {
  if (!fs.existsSync(disableAutoUpdateFilePath())) {
    return null
  }
  const ref = fs.readFileSync(disableAutoUpdateFilePath(), 'utf8').trim()
  return isDepotToolsRefValid(ref) ? ref : null
}

// Writes the enforced depot_tools ref to .disable_auto_update file. If ref is a
// falsy value, the file is removed.
function writeEnforcedDepotToolsRef(ref) {
  if (ref) {
    fs.writeFileSync(disableAutoUpdateFilePath(), ref)
  } else if (fs.existsSync(disableAutoUpdateFilePath())) {
    fs.unlinkSync(disableAutoUpdateFilePath())
  }
}

// Bootstrap CIPD, Python and other dependencies in depot_tools.
function bootstrapDepotTools(options) {
  if (process.platform === 'win32') {
    util.run(path.join(config.depotToolsDir, 'cipd_bin_setup.bat'), [], options)
    util.run(
      path.join(config.depotToolsDir, 'bootstrap', 'win_tools.bat'),
      [],
      options,
    )
  } else {
    util.run(path.join(config.depotToolsDir, 'ensure_bootstrap'), [], options)
  }
}

// Remove the depot_tools directory.
function removeDepotTools() {
  if (fs.existsSync(config.depotToolsDir)) {
    fs.rmSync(config.depotToolsDir, { recursive: true })
  }
}

function defaultDepotToolsDir() {
  return path.resolve(config.braveCoreDir, 'vendor', 'depot_tools')
}

function isDepotToolsRelocated() {
  return (
    path.relative(defaultDepotToolsDir(), path.resolve(config.depotToolsDir))
    !== ''
  )
}

// Creates a symlink (or junction on Windows) at brave/vendor/depot_tools
// pointing to config.depotToolsDir when the depot_tools path is overridden.
function ensureDepotToolsSymlink() {
  if (!isDepotToolsRelocated()) {
    return
  }

  const defaultDir = defaultDepotToolsDir()
  const depotToolsDir = path.resolve(config.depotToolsDir)

  const stat = fs.lstatSync(defaultDir, { throwIfNoEntry: false })
  if (stat) {
    if (stat.isSymbolicLink()) {
      const existingTarget = path.resolve(
        path.dirname(defaultDir),
        fs.readlinkSync(defaultDir),
      )
      if (path.relative(existingTarget, depotToolsDir) === '') {
        return
      }
      fs.unlinkSync(defaultDir)
    } else {
      const rel = path.relative(defaultDir, depotToolsDir)
      if (
        rel !== '..'
        && !rel.startsWith(`..${path.sep}`)
        && !path.isAbsolute(rel)
      ) {
        Log.error(
          `Overridden depot_tools path (${depotToolsDir}) cannot be inside `
            + `${defaultDir}.`,
        )
        process.exit(1)
      }
      Log.status(
        `Removing existing ${defaultDir} to link overridden `
          + `depot_tools (${depotToolsDir}).`,
      )
      fs.rmSync(defaultDir, { recursive: true, force: true })
    }
  }

  fs.mkdirSync(path.dirname(defaultDir), { recursive: true })
  Log.status(`Linking ${defaultDir} -> ${depotToolsDir}`)
  fs.symlinkSync(depotToolsDir, defaultDir, 'junction')
}

function installDepotTools(options = config.defaultOptions) {
  options.cwd = config.braveCoreDir

  // @ts-ignore
  const enforcedDepotToolsRef = config.getProjectRef('depot_tools', null)
  if (enforcedDepotToolsRef && !isDepotToolsRefValid(enforcedDepotToolsRef)) {
    Log.error(
      `Invalid depot_tools ref: ${enforcedDepotToolsRef}. `
        + 'Only full git revision is supported.',
    )
    process.exit(1)
  }

  // This guard is used to ensure that we don't have a partial or broken
  // checkout of depot_tools.
  const depotToolsGuard = new ActionGuard(
    `${config.depotToolsDir}_install.guard`,
    () => {
      Log.status('depot_tools checkout was interrupted. Cleaning up...')
      removeDepotTools()
    },
  )

  depotToolsGuard.run((wasInterrupted) => {
    if (
      !isDepotToolsRelocated()
      && fs
        .lstatSync(config.depotToolsDir, { throwIfNoEntry: false })
        ?.isSymbolicLink()
    ) {
      Log.status(
        `Removing symlink at ${config.depotToolsDir} because depot_tools path `
          + 'is no longer overridden.',
      )
      fs.unlinkSync(config.depotToolsDir)
    }

    // If we're modifying depot_tools reference, it's important to ensure a
    // clean checkout to re-bootstrap CIPD, Python and other dependencies.
    if (
      fs.existsSync(config.depotToolsDir)
      && enforcedDepotToolsRef !== readEnforcedDepotToolsRef()
    ) {
      Log.status(
        'depot_tools ref is updated. Removing existing checkout to '
          + 're-bootstrap all dependencies.',
      )
      removeDepotTools()
    }

    if (!fs.existsSync(config.depotToolsDir) || wasInterrupted) {
      Log.progressScope('install depot_tools', () => {
        util.run(
          'git',
          ['clone', config.depotToolsRepo, config.depotToolsDir],
          options,
        )
        // Bootstrap CIPD, Python and other dependencies.
        bootstrapDepotTools(options)
      })
    }

    if (enforcedDepotToolsRef !== readEnforcedDepotToolsRef()) {
      // Write the enforced ref to .disable_auto_update or remove the file to
      // re-enable auto-updates.
      writeEnforcedDepotToolsRef(enforcedDepotToolsRef)
      if (enforcedDepotToolsRef) {
        Log.progressScope(
          `switch depot_tools to ${enforcedDepotToolsRef}`,
          () => {
            util.fetchAndCheckoutRef(
              config.depotToolsDir,
              enforcedDepotToolsRef,
            )
            // Bootstrap CIPD, Python and other dependencies.
            bootstrapDepotTools(options)
          },
        )
      }
    }

    if (process.platform === 'win32' && isCI) {
      // Bootstrap gsutil on Windows to fix random LockFile issues.
      util.run(path.join(config.depotToolsDir, 'gsutil.py.bat'), [], {
        ...options,
        stdio: 'pipe',
      })
    }
  })

  ensureDepotToolsSymlink()
}

// Opt-out of chromium build telemetry. See for details:
// https://chromium.googlesource.com/chromium/tools/depot_tools/+/main/ninjalog.README.md
function optOutOfBuildTelemetry() {
  const buildTelemetryPath = path.join(
    config.depotToolsDir,
    'build_telemetry.py',
  )
  if (fs.existsSync(buildTelemetryPath)) {
    util.run('vpython3', [buildTelemetryPath, 'opt-out'], config.defaultOptions)
  }

  // The old way to opt-out of chromium build telemetry.
  // Could be removed after https://crrev.com/c/5669094 is merged.
  const ninjalogUploaderWrapperPath = path.join(
    config.depotToolsDir,
    'ninjalog_uploader_wrapper.py',
  )
  if (fs.existsSync(ninjalogUploaderWrapperPath)) {
    util.run(
      'vpython3',
      [ninjalogUploaderWrapperPath, 'opt-out'],
      config.defaultOptions,
    )
  }
}

export default {
  installDepotTools,
  optOutOfBuildTelemetry,
}
