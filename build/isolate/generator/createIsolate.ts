// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Creates test isolates: archives with gtest-based test binaries, their
// runtime dependencies and a runner (build/isolate/runner) to run them on
// another host. See build/isolate/README.md.

import assert from 'node:assert'
import { spawnSync } from 'node:child_process'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import { type IsolateManifest, MANIFEST_FILE_NAME } from '../runner/manifest.ts'
import type { TestOptions } from '../../commands/lib/buildOptions.ts'
import type { Config } from '../../commands/lib/config.ts'
import * as Log from '../../commands/lib/log.ts'
import {
  getTestRunArgs,
  getTestRunDataFiles,
  getTestRunEnvDefaults,
} from '../../commands/lib/testRunSpec.ts'
import {
  getTestBinary,
  resolveTestSuites,
} from '../../commands/lib/testUtils.ts'

// Isolate layout, as expected by build/isolate/run.mts and
// build/isolate/runner/runner.ts.
const ENTRYPOINT_FILE_NAME = 'run.mts'
const RUNNER_DIR_NAME = 'runner'
const SRC_DIR_NAME = 'src'

// Files of build/isolate/runner to copy into the isolate runner directory.
const RUNNER_FILES = ['args.ts', 'manifest.ts', 'package.json', 'runner.ts']

function shellQuote(arg: string): string {
  return `'${arg.replaceAll("'", "'\\''")}'`
}

// Returns the pixz executable to use: the CIPD binary fetched via brave/DEPS
// on Linux x64, or `pixz` from PATH otherwise.
export function getPixzBinary(
  braveCoreDir: string,
  platform: NodeJS.Platform = process.platform,
  arch: string = process.arch,
): string {
  if (platform === 'linux' && arch === 'x64') {
    return path.join(braveCoreDir, 'third_party', 'pixz', 'bin', 'pixz')
  }
  return 'pixz'
}

// Returns whether the relative path `file` points outside of its base.
function isOutside(file: string) {
  return (
    file === '..' || file.startsWith('..' + path.sep) || path.isAbsolute(file)
  )
}

function getOutputDirRelativeToSrc(config: Config) {
  const outputDir = path.relative(config.srcDir, config.outputDir)
  if (isOutside(outputDir)) {
    throw new Error(
      `The output directory ${config.outputDir} must be inside ${config.srcDir}`,
    )
  }
  return outputDir
}

export function createIsolateManifest(
  config: Config,
  tests: string[],
  options: TestOptions,
  passthroughArgs: string[],
  isTeamcity: boolean,
  groups: Record<string, string[]>,
): IsolateManifest {
  const cwd = path.posix.join(
    options.isolate_data_dir,
    SRC_DIR_NAME,
    getOutputDirRelativeToSrc(config),
  )
  return {
    suites: tests.map((suite) => ({
      name: suite,
      cwd,
      binary: path.relative(config.outputDir, getTestBinary(config, suite)),
      args: getTestRunArgs(config, suite, options, passthroughArgs, {
        pathStyle: 'relative',
        isTeamcity,
      }),
      envDefaults: getTestRunEnvDefaults(config, suite, {
        pathStyle: 'relative',
      }),
    })),
    ...(Object.keys(groups).length > 0 ? { groups } : {}),
  }
}

// Returns the files the isolate needs, relative to the source directory: the
// runtime deps of each test, which gn writes to <out_dir>/<test>.runtime_deps
// (see testing/test.gni), and the files its command line references.
export function collectIsolateFiles(config: Config, tests: string[]): string[] {
  const files = new Set<string>()
  const addFile = (absolutePath: string) => {
    const file = path.relative(config.srcDir, absolutePath)
    if (file === '' || isOutside(file)) {
      throw new Error(`${absolutePath} is outside of ${config.srcDir}`)
    }
    files.add(file)
  }

  for (const suite of tests) {
    const runtimeDepsFile = path.join(config.outputDir, `${suite}.runtime_deps`)
    if (!fs.existsSync(runtimeDepsFile)) {
      throw new Error(
        `${runtimeDepsFile} doesn't exist: ${suite} isn't a test target, or `
          + 'a test group without <out_dir>/<group>.json',
      )
    }
    for (const line of fs.readFileSync(runtimeDepsFile, 'utf8').split('\n')) {
      if (line.trim() !== '') {
        addFile(path.resolve(config.outputDir, line.trim()))
      }
    }
    getTestRunDataFiles(config, suite).forEach(addFile)
  }

  // Not a test dependency: lets CI check the features the isolate supports.
  addFile(path.join(config.braveCoreDir, 'build', '.ci_features'))

  return [...files].sort()
}

// Writes the isolate archive (tar.xz) to `outputFile`.
export function writeIsolateArchive(
  config: Config,
  manifest: IsolateManifest,
  files: string[],
  outputFile: string,
  dataDirName: string,
  braveCoreDir: string = config.braveCoreDir,
) {
  const isolateDir = path.join(braveCoreDir, 'build', 'isolate')
  const pixz = getPixzBinary(braveCoreDir)
  Log.status(`Creating ${outputFile}`)
  const stagingDir = fs.mkdtempSync(path.join(os.tmpdir(), 'brave-isolate-'))
  try {
    const stagingRunnerDir = path.join(stagingDir, RUNNER_DIR_NAME)
    fs.mkdirSync(stagingRunnerDir)
    fs.copyFileSync(
      path.join(isolateDir, ENTRYPOINT_FILE_NAME),
      path.join(stagingDir, ENTRYPOINT_FILE_NAME),
    )
    for (const file of RUNNER_FILES) {
      fs.copyFileSync(
        path.join(isolateDir, RUNNER_DIR_NAME, file),
        path.join(stagingRunnerDir, file),
      )
    }
    fs.writeFileSync(
      path.join(stagingDir, MANIFEST_FILE_NAME),
      JSON.stringify(manifest, null, 2) + '\n',
    )

    // Archive the source files through a symlink, so they land in the data
    // directory without being copied.
    const dataDir = path.join(stagingDir, dataDirName)
    fs.mkdirSync(dataDir)
    fs.symlinkSync(config.srcDir, path.join(dataDir, SRC_DIR_NAME))

    const fileList = path.join(stagingDir, 'files.txt')
    fs.writeFileSync(
      fileList,
      files
        .map((file) => path.posix.join(dataDirName, SRC_DIR_NAME, file))
        .join('\n') + '\n',
    )

    const output = path.resolve(outputFile)
    fs.mkdirSync(path.dirname(output), { recursive: true })
    const result = spawnSync(
      'tar',
      [
        '-C',
        stagingDir,
        '-c',
        '-I',
        // Fastest compression (close to the drive speed), low size diff cost.
        `${shellQuote(pixz)} -0`,
        // Prints the archived size about every 500 MiB.
        '--checkpoint=50000',
        '--checkpoint-action=echo=%T',
        '--totals',
        '--hard-dereference',
        '-f',
        output,
        ENTRYPOINT_FILE_NAME,
        MANIFEST_FILE_NAME,
        RUNNER_DIR_NAME,
        '--verbatim-files-from',
        '-T',
        fileList,
      ],
      { stdio: 'inherit' },
    )
    if (result.error) {
      throw result.error
    }
    if (result.status !== 0) {
      throw new Error(`tar failed with exit code ${result.status}`)
    }
    Log.status(`Created ${outputFile}`)
  } finally {
    fs.rmSync(stagingDir, { recursive: true, force: true })
  }
}

// Exits with an error if an isolate can't be created with `options`. Called
// before the build, so that it doesn't run in vain.
export function checkIsolateOptions(config: Config, options: TestOptions) {
  if (process.platform !== 'linux' && process.platform !== 'darwin') {
    Log.error('Creating test isolates is only supported on Linux and macOS')
    process.exit(1)
  }
  if (config.isMobile()) {
    Log.error(`Test isolates aren't supported for ${config.targetOS}`)
    process.exit(1)
  }
  if (
    !spawnSync('tar', ['--version'], {
      encoding: 'utf8',
    }).stdout?.includes('GNU tar')
  ) {
    Log.error('GNU tar is required to create test isolates')
    process.exit(1)
  }
  const pixz = getPixzBinary(config.braveCoreDir)
  if (spawnSync(pixz, ['-h'], { stdio: 'ignore' }).error) {
    Log.error(`${pixz} is required to create test isolates`)
    process.exit(1)
  }
  const unsupportedOptions = {
    '--base': options.base,
    '--output_xml': options.output_xml,
    '--skip_run': options.skip_run,
  }
  for (const [name, value] of Object.entries(unsupportedOptions)) {
    if (value) {
      Log.error(`${name} is not supported with --isolate`)
      process.exit(1)
    }
  }
  const dataDirName = options.isolate_data_dir
  if (
    !/^[\w.-]+$/.test(dataDirName)
    || dataDirName === '.'
    || dataDirName === '..'
    || dataDirName === RUNNER_DIR_NAME
  ) {
    Log.error(`Invalid --isolate_data_dir: ${dataDirName}`)
    process.exit(1)
  }
}

// Creates the isolate archive `options.isolate` for the built `suites`.
export function createIsolate(
  config: Config,
  suites: string[],
  options: TestOptions,
  passthroughArgs: string[],
) {
  const outputFile = options.isolate
  assert(outputFile)
  // Test groups are expanded again after the build, which writes the
  // <out_dir>/<group>.json files of new output directories.
  const { tests, groups } = resolveTestSuites(config, suites)
  Log.status(`Isolating ${tests.length} tests: ${tests.join(', ')}`)
  writeIsolateArchive(
    config,
    // TeamCity-only args are inert without the TeamCity reporter, which is
    // enabled on the host that runs the isolate, so they're always included.
    createIsolateManifest(
      config,
      tests,
      options,
      passthroughArgs,
      true,
      groups,
    ),
    collectIsolateFiles(config, tests),
    outputFile,
    options.isolate_data_dir,
  )
}
