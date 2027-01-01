// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import type { Config } from './config.ts'
import {
  getApplicableFilters,
  getBraveDevtoolsFrontendTests,
  getTestsToRun,
  parseTestSuites,
  resolveTestSuites,
} from './testUtils.ts'

let srcDir: string
let braveFilterDir: string
let upstreamFilterDir: string

function makeConfig(overrides: { targetOS?: string; is_asan?: boolean } = {}) {
  const config = {
    srcDir,
    outputDir: path.join(srcDir, 'out', 'Release'),
    braveCoreDir: path.join(srcDir, 'brave'),
    targetOS: 'linux',
    targetArch: 'x64',
    is_asan: undefined,
    ...overrides,
  }
  return config as unknown as Config
}

function writeFilter(dir: string, fileName: string) {
  fs.mkdirSync(dir, { recursive: true })
  const filterPath = path.join(dir, fileName)
  fs.writeFileSync(filterPath, '-Foo.Bar\n', 'utf8')
  return filterPath
}

beforeEach(() => {
  srcDir = fs.mkdtempSync(path.join(os.tmpdir(), 'test-utils-'))
  braveFilterDir = path.join(srcDir, 'brave', 'test', 'filters')
  upstreamFilterDir = path.join(srcDir, 'testing', 'buildbot', 'filters')
})

afterEach(() => {
  fs.rmSync(srcDir, { recursive: true, force: true })
})

describe('getApplicableFilters', () => {
  it.each([
    { targetOS: 'linux', fileName: 'browser_tests-linux.filter' },
    { targetOS: 'mac', fileName: 'browser_tests-mac.filter' },
    { targetOS: 'win', fileName: 'browser_tests-win.filter' },
    { targetOS: 'android', fileName: 'browser_tests-android.filter' },
  ])(
    'names the brave filter after the target os, $targetOS',
    ({ targetOS, fileName }) => {
      expect(
        getApplicableFilters(makeConfig({ targetOS }), 'browser_tests', {
          includeMissing: true,
        }),
      ).toContain(path.join(braveFilterDir, fileName))
    },
  )

  it.each([
    { targetOS: 'linux', fileName: 'linux.asan.browser_tests.filter' },
    { targetOS: 'mac', fileName: 'mac.asan.browser_tests.filter' },
    { targetOS: 'win', fileName: 'win.asan.browser_tests.filter' },
    { targetOS: 'android', fileName: 'android.asan.browser_tests.filter' },
  ])(
    'names the upstream filter after the target os, $targetOS',
    ({ targetOS, fileName }) => {
      expect(
        getApplicableFilters(
          makeConfig({ targetOS, is_asan: true }),
          'browser_tests',
          { includeMissing: true },
        ),
      ).toContain(path.join(upstreamFilterDir, fileName))
    },
  )

  it('picks up the upstream asan filter of the suite being run', () => {
    const filterPath = writeFilter(
      upstreamFilterDir,
      'linux.asan.browser_tests.filter',
    )

    expect(
      getApplicableFilters(makeConfig({ is_asan: true }), 'browser_tests'),
    ).toEqual([filterPath])
  })

  it('leaves out the upstream asan filter when not running asan', () => {
    writeFilter(upstreamFilterDir, 'linux.asan.browser_tests.filter')

    expect(getApplicableFilters(makeConfig(), 'browser_tests')).toEqual([])
  })

  it('leaves out an upstream filter upstream does not have', () => {
    writeFilter(upstreamFilterDir, 'linux.asan.browser_tests.filter')

    expect(
      getApplicableFilters(makeConfig({ is_asan: true }), 'unit_tests'),
    ).toEqual([])
  })

  it('adds the updater_tests filters to updater_tests_system', () => {
    const sharedFilterPath = writeFilter(
      braveFilterDir,
      'updater_tests-win.filter',
    )
    const systemFilterPath = writeFilter(
      braveFilterDir,
      'updater_tests_system-win.filter',
    )

    expect(
      getApplicableFilters(
        makeConfig({ targetOS: 'win' }),
        'updater_tests_system',
      ),
    ).toEqual([sharedFilterPath, systemFilterPath])
  })

  it('appends the upstream filter to the brave ones', () => {
    const braveFilterPath = writeFilter(
      braveFilterDir,
      'browser_tests-linux.filter',
    )
    const upstreamFilterPath = writeFilter(
      upstreamFilterDir,
      'linux.asan.browser_tests.filter',
    )

    expect(
      getApplicableFilters(makeConfig({ is_asan: true }), 'browser_tests'),
    ).toEqual([braveFilterPath, upstreamFilterPath])
  })
})

describe('parseTestSuites', () => {
  it('splits suites and gn labels, dropping duplicates', () => {
    expect(
      parseTestSuites(
        'brave_unit_tests, //brave/test:brave_browser_tests,,brave_unit_tests',
      ),
    ).toEqual(['brave_unit_tests', 'brave_browser_tests'])
  })
})

describe('resolveTestSuites', () => {
  it('recursively expands nested test groups and records group mappings', () => {
    const config = makeConfig()
    fs.mkdirSync(config.outputDir, { recursive: true })
    fs.writeFileSync(
      path.join(config.outputDir, 'unit_tests_group.json'),
      JSON.stringify(['//a:a_unittests', '//b:b_unittests']),
    )
    fs.writeFileSync(
      path.join(config.outputDir, 'all_tests.json'),
      JSON.stringify([':unit_tests_group', '//b:browser_tests']),
    )

    expect(
      resolveTestSuites(config, ['all_tests', 'browser_tests', 'c']),
    ).toEqual({
      tests: ['a_unittests', 'b_unittests', 'browser_tests', 'c'],
      groups: {
        unit_tests_group: ['a_unittests', 'b_unittests'],
        all_tests: ['a_unittests', 'b_unittests', 'browser_tests'],
      },
    })
    expect(getTestsToRun(config, 'all_tests')).toEqual([
      'a_unittests',
      'b_unittests',
      'browser_tests',
    ])
  })

  it('throws on cyclic test group dependencies', () => {
    const config = makeConfig()
    fs.mkdirSync(config.outputDir, { recursive: true })
    fs.writeFileSync(
      path.join(config.outputDir, 'group_a.json'),
      JSON.stringify([':group_b']),
    )
    fs.writeFileSync(
      path.join(config.outputDir, 'group_b.json'),
      JSON.stringify([':group_a']),
    )

    expect(() => resolveTestSuites(config, ['group_a'])).toThrow(
      /Cyclic test group dependency/,
    )
  })
})

describe('getBraveDevtoolsFrontendTests', () => {
  it("lists Brave's tests as paths in the devtools-frontend checkout", () => {
    const frontEnd = path.join(
      srcDir,
      'brave',
      'third_party',
      'devtools-frontend',
      'src',
      'front_end',
    )
    for (const file of [
      'panels/network/Foo.test.ts',
      'panels/network/Foo.ts',
      'core/sdk/Bar.test.ts',
    ]) {
      fs.mkdirSync(path.dirname(path.join(frontEnd, file)), { recursive: true })
      fs.writeFileSync(path.join(frontEnd, file), '')
    }

    expect(getBraveDevtoolsFrontendTests(makeConfig())).toEqual([
      'front_end/core/sdk/Bar.test.ts',
      'front_end/panels/network/Foo.test.ts',
    ])
  })
})
