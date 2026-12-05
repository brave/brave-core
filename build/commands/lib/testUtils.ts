// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import fs from 'fs-extra'
import { globSync } from 'node:fs'
import path from 'node:path'
import type { Config } from './config.ts'

// HACK: determines the executable path from the gn target name
// Alternative: gn desc <buildDir> <target> outputs --format=json
// TODO(https://github.com/brave/brave-browser/issues/48118): is there a better way of doing this?
export function gnTargetToExecutableName(str: string): string {
  return str.split(':').at(-1)!.split('(')[0]!
}

// Splits a comma-separated list of test suites, which may also be given as gn
// labels (e.g. //brave/test:brave_browser_tests).
export function parseTestSuites(value: string): string[] {
  const suites = value
    .split(',')
    .map((suite) => suite.trim())
    .filter((suite) => suite !== '')
    .map((suite) =>
      suite.startsWith('//') ? gnTargetToExecutableName(suite) : suite,
    )
  return [...new Set(suites)]
}

export function getTestBinary(config: Config, suite: string) {
  let testBinary = suite
  if (testBinary === 'brave_java_unit_tests') {
    testBinary = path.join('bin', 'run_brave_java_unit_tests')
  } else if (testBinary === 'brave_junit_tests') {
    testBinary = path.join('bin', 'run_brave_junit_tests')
  }

  if (config.isIOS()) {
    testBinary = path.join(`${testBinary}.app`)
  }

  if (config.targetOS === 'win') {
    testBinary = path.join(`${testBinary}.exe`)
  }
  return path.join(config.outputDir, testBinary)
}

export const devtoolsFrontendTestSuite = 'devtools_frontend_unittests'

export function getBrowserBinary(config: Config): string {
  const binary = path.join(config.outputDir, 'brave')
  if (process.platform === 'win32') {
    return `${binary}.exe`
  }
  if (process.platform === 'darwin') {
    return fs
      .readFileSync(`${binary}_helper`, 'utf-8')
      .trim()
      .replace(/\\ /g, ' ')
  }
  return binary
}

// Brave's own DevTools frontend tests, as paths in the devtools-frontend
// checkout, where the build hardlinks them next to upstream's.
export function getBraveDevtoolsFrontendTests(config: Config): string[] {
  const braveDevtoolsDir = path.join(
    config.braveCoreDir,
    'third_party',
    'devtools-frontend',
    'src',
  )
  return globSync('front_end/**/*.test.ts', { cwd: braveDevtoolsDir })
    .map((test) => test.split(path.sep).join('/'))
    .sort()
}

export function getChromiumTestsSuites(config: Config) {
  return getTestsToRun(config, 'chromium_unit_tests').concat(['browser_tests'])
}

export function getTestGroupDeps(testDepFile: string): string[] {
  if (fs.existsSync(testDepFile)) {
    const suiteDepNames: string[] = JSON.parse(
      fs.readFileSync(testDepFile, { encoding: 'utf-8' }),
    )
    return suiteDepNames.map(gnTargetToExecutableName)
  } else {
    return []
  }
}

// Recursively expands test groups (from <out_dir>/<group>.json) into their
// leaf test binaries, returning the deduplicated tests in order along with
// each expanded group mapped to its leaf tests.
export function resolveTestSuites(
  config: Config,
  suites: string[],
): { tests: string[]; groups: Record<string, string[]> } {
  const groups: Record<string, string[]> = {}
  const visiting = new Set<string>()

  const expand = (suite: string): string[] => {
    if (visiting.has(suite)) {
      throw new Error(`Cyclic test group dependency involving ${suite}`)
    }
    const cached = Object.hasOwn(groups, suite) ? groups[suite] : undefined
    if (cached !== undefined) {
      return cached
    }
    const deps = getTestGroupDeps(path.join(config.outputDir, `${suite}.json`))
    if (deps.length === 0) {
      return [suite]
    }
    visiting.add(suite)
    const expanded = [...new Set(deps.flatMap(expand))]
    visiting.delete(suite)
    groups[suite] = expanded
    return expanded
  }

  const tests = [...new Set(suites.flatMap(expand))]
  return { tests, groups }
}

export function getTestsToRun(config: Config, suite: string): string[] {
  return resolveTestSuites(config, [suite]).tests
}

// Returns a list of paths to files containing all the filters that would apply
// to the current test suite. Include missing paths when detecting changes to
// deleted filters.
//
// For instance, for Windows 64-bit and assuming all the filters files exist
// in the filesystem, this method would return paths to the following files:
//   - unit-tests.filter          -> Base filters
//   - unit_tests-win.filters:    -> OS specific
//   - unit_tests-win-x86.filters -> OS & Architecture specific
//
// Each filter is looked up both in test/filters/ (hand-written) and in
// test/filters/generated/ (auto-generated upstream flake filters, see
// tools/chromium_tests_analysis/update-upstream-flake-filters.py).
export function getApplicableFilters(
  config: Config,
  suite: string,
  { includeMissing = false } = {},
) {
  const suites = (additionalSuiteFilters[suite] ?? []).concat(suite)
  return suites.flatMap((s) => getSuiteFilters(config, s, includeMissing))
}

// Suites that run another suite's tests and therefore take its filters too.
// updater_tests_system is updater_tests for a system-wide install.
const additionalSuiteFilters: Record<string, string[]> = {
  updater_tests_system: ['updater_tests'],
}

function getSuiteFilters(
  config: Config,
  suite: string,
  includeMissing: boolean,
) {
  let filterFilePaths: string[] = []

  let possibleFilters: string[] = [
    suite,
    [suite, config.targetOS].join('-'),
    [suite, config.targetOS, config.targetArch].join('-'),
  ]

  // Upstream names its filters after the mode they apply to rather than after
  // a build config (see the README in testing/buildbot/filters/), so they get
  // names of their own.
  let possibleUpstreamFilters: string[] = []

  // If you make changes to the list of *san variants here, also update
  // update-upstream-flake-filters.py.
  if (config.is_ubsan) {
    possibleFilters.push([suite, config.targetOS, 'ubsan'].join('-'))
  }

  if (config.is_asan) {
    possibleFilters.push([suite, config.targetOS, 'asan'].join('-'))
    possibleUpstreamFilters.push([config.targetOS, 'asan', suite].join('.'))
  }

  if (config.is_msan) {
    possibleFilters.push([suite, config.targetOS, 'msan'].join('-'))
  }

  const filterDirs = [
    path.join(config.braveCoreDir, 'test', 'filters'),
    path.join(config.braveCoreDir, 'test', 'filters', 'generated'),
  ]
  possibleFilters.forEach((filterName) => {
    for (const filterDir of filterDirs) {
      let filterFilePath = path.join(filterDir, `${filterName}.filter`)
      if (includeMissing || fs.existsSync(filterFilePath)) {
        filterFilePaths.push(filterFilePath)
      }
    }
  })

  const upstreamFilterDir = path.join(
    config.srcDir,
    'testing',
    'buildbot',
    'filters',
  )
  possibleUpstreamFilters.forEach((filterName) => {
    let filterFilePath = path.join(upstreamFilterDir, `${filterName}.filter`)
    if (includeMissing || fs.existsSync(filterFilePath)) {
      filterFilePaths.push(filterFilePath)
    }
  })

  return filterFilePaths
}

export function getDefaultTestSuiteArgs(testSuite: string): string[] {
  switch (testSuite) {
    case 'brave_network_audit_tests':
      return [
        '--ui-test-action-timeout=320000',
        '--test-launcher-timeout=2200000',
      ]
    default:
      return []
  }
}
