// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { spawnSync } from 'node:child_process'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import type { TestOptions } from '../../commands/lib/buildOptions.ts'
import type { Config } from '../../commands/lib/config.ts'
import * as Log from '../../commands/lib/log.ts'
import {
  checkIsolateOptions,
  collectIsolateFiles,
  createIsolateManifest,
  getPixzBinary,
  writeIsolateArchive,
} from './createIsolate.ts'
import rootDir from '../../commands/lib/rootDir.cjs'

const realBraveCoreDir = path.resolve(rootDir, 'src/brave')

let tmpDir: string
let srcDir: string
let outputDir: string

function makeConfig() {
  return {
    srcDir,
    outputDir,
    // Tests run from the brave directory.
    braveCoreDir: srcDir,
    targetOS: 'linux',
    targetArch: 'x64',
    isIOS: () => false,
    isAndroid: () => false,
    isMobile: () => false,
    isAsan: () => false,
    isLsan: () => false,
  } as unknown as Config
}

const options = {
  v: 0,
  test_launcher_jobs: 4,
  isolate_data_dir: 'data',
} as TestOptions

function writeFile(file: string, content = '', mode = 0o644) {
  const filePath = path.join(srcDir, file)
  fs.mkdirSync(path.dirname(filePath), { recursive: true })
  fs.writeFileSync(filePath, content, { mode })
  return filePath
}

beforeEach(() => {
  tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'create-isolate-'))
  srcDir = path.join(tmpDir, 'src')
  outputDir = path.join(srcDir, 'out', 'Release')
  fs.mkdirSync(outputDir, { recursive: true })
  writeFile('build/.ci_features')
})

afterEach(() => {
  fs.rmSync(tmpDir, { recursive: true, force: true })
})

const describeOnLinux =
  process.platform === 'linux' && process.arch === 'x64'
    ? describe
    : describe.skip

describe('getPixzBinary', () => {
  it('uses the DEPS pixz binary on Linux x64', () => {
    expect(getPixzBinary('/workspace/src/brave', 'linux', 'x64')).toBe(
      path.join('/workspace/src/brave', 'third_party', 'pixz', 'bin', 'pixz'),
    )
  })

  it('uses pixz from PATH on other platforms and architectures', () => {
    expect(getPixzBinary('/workspace/src/brave', 'darwin', 'arm64')).toBe(
      'pixz',
    )
    expect(getPixzBinary('/workspace/src/brave', 'linux', 'arm64')).toBe('pixz')
  })
})

describeOnLinux('checkIsolateOptions', () => {
  it('accepts the fetched pixz binary in braveCoreDir', () => {
    const config = {
      ...makeConfig(),
      braveCoreDir: realBraveCoreDir,
    } as unknown as Config
    const exit = jest.spyOn(process, 'exit').mockImplementation(((
      code: number,
    ) => {
      throw new Error(`process.exit(${code}) called`)
    }) as never)

    expect(() => checkIsolateOptions(config, options)).not.toThrow()
    expect(exit).not.toHaveBeenCalled()
  })

  it('exits if the DEPS pixz binary is missing from braveCoreDir', () => {
    const exit = jest.spyOn(process, 'exit').mockImplementation(((
      code: number,
    ) => {
      throw new Error(`process.exit(${code}) called`)
    }) as never)
    const logError = jest.spyOn(Log, 'error').mockImplementation(() => {})

    expect(() => checkIsolateOptions(makeConfig(), options)).toThrow(
      'process.exit(1) called',
    )
    expect(exit).toHaveBeenCalledWith(1)
    expect(logError).toHaveBeenCalledWith(
      `${getPixzBinary(srcDir)} is required to create test isolates`,
    )
  })
})

describeOnLinux('createIsolateManifest', () => {
  it('describes how to run each test relative to the manifest', () => {
    writeFile('test/filters/browser_tests.filter')
    expect(
      createIsolateManifest(
        makeConfig(),
        ['browser_tests'],
        options,
        ['--y'],
        false,
        { all_tests: ['browser_tests'] },
      ),
    ).toEqual({
      suites: [
        {
          name: 'browser_tests',
          cwd: 'data/src/out/Release',
          binary: 'browser_tests',
          args: [
            '--enable-logging=stderr',
            '--v=0',
            '--test-launcher-jobs=4',
            '--y',
            '--test-launcher-filter-file=../../test/filters/browser_tests.filter',
          ],
          envDefaults: {
            LLVM_PROFILE_FILE: 'coverage/browser_tests/%4m.profraw',
          },
        },
      ],
      groups: { all_tests: ['browser_tests'] },
    })
  })
})

describeOnLinux('collectIsolateFiles', () => {
  it('collects runtime deps and filters relative to the source dir', () => {
    writeFile('test/filters/a_tests.filter')
    writeFile('out/Release/a_tests.runtime_deps', './a_tests\n../../data/\n')
    writeFile('out/Release/b_tests.runtime_deps', './b_tests\n../../data/\n')
    expect(collectIsolateFiles(makeConfig(), ['a_tests', 'b_tests'])).toEqual([
      'build/.ci_features',
      'data',
      'out/Release/a_tests',
      'out/Release/b_tests',
      'test/filters/a_tests.filter',
    ])
  })

  it('rejects files outside of the source dir', () => {
    writeFile('out/Release/a_tests.runtime_deps', '../../../outside\n')
    expect(() => collectIsolateFiles(makeConfig(), ['a_tests'])).toThrow(
      /is outside of/,
    )
  })

  it('accepts files whose names start with dots', () => {
    writeFile('out/Release/a_tests.runtime_deps', '../../..data\n')
    expect(collectIsolateFiles(makeConfig(), ['a_tests'])).toEqual([
      '..data',
      'build/.ci_features',
    ])
  })

  it('rejects targets without runtime deps', () => {
    expect(() => collectIsolateFiles(makeConfig(), ['a_group'])).toThrow(
      /a_group isn't a test target/,
    )
  })
})

describeOnLinux('writeIsolateArchive', () => {
  it('creates an archive that runs its tests', () => {
    writeFile(
      'out/Release/fake_tests',
      '#!/bin/sh\necho "$@" > args.txt\nexit "${FAKE_STATUS:-0}"\n',
      0o755,
    )
    writeFile('out/Release/fake_data/data.txt', 'data')
    writeFile('test/filters/fake_tests.filter')
    writeFile(
      'out/Release/fake_tests.runtime_deps',
      './fake_tests\n./fake_data/\n',
    )

    const config = makeConfig()
    const tests = ['fake_tests']
    const archive = path.join(tmpDir, 'isolate', 'tests.tar.xz')
    writeIsolateArchive(
      config,
      createIsolateManifest(config, tests, options, [], false, {}),
      collectIsolateFiles(config, tests),
      archive,
      'data',
      realBraveCoreDir,
    )

    const extractDir = path.join(tmpDir, 'extract')
    fs.mkdirSync(extractDir)
    expect(spawnSync('tar', ['-xJf', archive, '-C', extractDir]).status).toBe(0)
    const listing = spawnSync('tar', ['-tJf', archive], { encoding: 'utf8' })
      .stdout.split('\n')
      .filter((line) => line !== '' && !line.endsWith('/'))
      .sort()
    expect(listing).toEqual([
      'data/src/build/.ci_features',
      'data/src/out/Release/fake_data/data.txt',
      'data/src/out/Release/fake_tests',
      'data/src/test/filters/fake_tests.filter',
      'manifest.json',
      'run.mts',
      'runner/args.ts',
      'runner/manifest.ts',
      'runner/package.json',
      'runner/runner.ts',
    ])

    const runMts = path.join(extractDir, 'run.mts')
    const run = (env: NodeJS.ProcessEnv = {}) =>
      spawnSync(process.execPath, [runMts, '--extra'], {
        encoding: 'utf8',
        env: { ...process.env, ...env },
      })

    expect(run().status).toBe(0)
    expect(
      fs.readFileSync(
        path.join(extractDir, 'data/src/out/Release/args.txt'),
        'utf8',
      ),
    ).toBe(
      '--enable-logging=stderr --v=0 --test-launcher-jobs=4 '
        + '--test-launcher-filter-file=../../test/filters/fake_tests.filter '
        + '--extra\n',
    )
    expect(run({ FAKE_STATUS: '3' }).status).toBe(3)
  })

  it('uses the given data dir name', () => {
    writeFile('out/Release/fake_tests.exe')
    writeFile('out/Release/fake_tests.runtime_deps', './fake_tests.exe\n')

    const config = { ...makeConfig(), targetOS: 'win' } as unknown as Config
    const tests = ['fake_tests']
    const archive = path.join(tmpDir, 'tests.tar.xz')
    writeIsolateArchive(
      config,
      createIsolateManifest(
        config,
        tests,
        { ...options, isolate_data_dir: 'test_data' },
        [],
        false,
        {},
      ),
      collectIsolateFiles(config, tests),
      archive,
      'test_data',
      realBraveCoreDir,
    )

    const listing = spawnSync('tar', ['-tJf', archive], { encoding: 'utf8' })
      .stdout.split('\n')
      .filter((line) => line !== '' && !line.endsWith('/'))
      .sort()
    expect(listing).toEqual([
      'manifest.json',
      'run.mts',
      'runner/args.ts',
      'runner/manifest.ts',
      'runner/package.json',
      'runner/runner.ts',
      'test_data/src/build/.ci_features',
      'test_data/src/out/Release/fake_tests.exe',
    ])
    const manifest = JSON.parse(
      spawnSync('tar', ['-xJOf', archive, 'manifest.json'], {
        encoding: 'utf8',
      }).stdout,
    )
    expect(manifest.suites[0].cwd).toBe('test_data/src/out/Release')
  })

  it('fails if a file to isolate does not exist', () => {
    writeFile('out/Release/fake_tests')
    writeFile(
      'out/Release/fake_tests.runtime_deps',
      './fake_tests\n./missing\n',
    )

    const config = makeConfig()
    const tests = ['fake_tests']
    expect(() =>
      writeIsolateArchive(
        config,
        createIsolateManifest(config, tests, options, [], false, {}),
        collectIsolateFiles(config, tests),
        path.join(tmpDir, 'tests.tar.xz'),
        'data',
        realBraveCoreDir,
      ),
    ).toThrow(/tar failed/)
  })

  it('fails if the DEPS pixz binary is missing', () => {
    writeFile('out/Release/fake_tests')
    writeFile('out/Release/fake_tests.runtime_deps', './fake_tests\n')
    const fakeBraveDir = path.join(tmpDir, 'fake_brave')
    fs.mkdirSync(path.join(fakeBraveDir, 'build'), { recursive: true })
    fs.symlinkSync(
      path.join(realBraveCoreDir, 'build', 'isolate'),
      path.join(fakeBraveDir, 'build', 'isolate'),
    )

    const config = makeConfig()
    const tests = ['fake_tests']
    expect(() =>
      writeIsolateArchive(
        config,
        createIsolateManifest(config, tests, options, [], false, {}),
        collectIsolateFiles(config, tests),
        path.join(tmpDir, 'tests.tar.xz'),
        'data',
        fakeBraveDir,
      ),
    ).toThrow(/tar failed/)
  })
})
