// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import path from 'node:path'
import os from 'node:os'
import fs from 'fs-extra'
import rootDir from './rootDir.ts'
import updatePatches, { exclusionsFilter } from './updatePatches.ts'
import util from './util.ts'

const dirPrefixTmp = 'brave-browser-test-update-patches-'

const sourceName = 'source.cc'
const initialContent = 'line one\nline two\n'
const modifiedContent = 'line one\nline two modified\n'

function runGit(repoPath, args) {
  return util.runAsync('git', args, { cwd: repoPath, verbose: false })
}

// Writes the patch for `repoRelativePath` the same way plaster and
// update_patches do, so a test can set up an "up-to-date" plaster-managed patch
// on disk for update_patches to compare against.
async function writePatchAsPlaster(repoPath, patchDirPath, repoRelativePath) {
  const patchContents = await runGit(repoPath, [
    'diff',
    '--no-ext-diff',
    '--src-prefix=a/',
    '--dst-prefix=b/',
    '--default-prefix',
    '--full-index',
    repoRelativePath,
  ])
  const patchFilename = repoRelativePath.replace(/\//g, '-') + '.patch'
  await fs.writeFile(path.join(patchDirPath, patchFilename), patchContents)
  return patchFilename
}

describe('updatePatches plaster detection', function () {
  let repoPath, patchPath, sourcePath

  beforeEach(async function () {
    patchPath = await fs.mkdtemp(
      path.join(os.tmpdir(), dirPrefixTmp + 'patches-'),
    )
    repoPath = await fs.mkdtemp(path.join(os.tmpdir(), dirPrefixTmp + 'repo-'))
    sourcePath = path.join(repoPath, sourceName)

    await runGit(repoPath, ['init'])
    await runGit(repoPath, ['config', 'user.email', 'unittests@local'])
    await runGit(repoPath, ['config', 'user.name', 'Unit Tests'])
    await runGit(repoPath, ['config', 'commit.gpgsign', 'false'])
    await fs.writeFile(sourcePath, initialContent)
    await runGit(repoPath, ['add', '.'])
    await runGit(repoPath, ['commit', '-m', 'initial'])
    // Modify the source so it shows up as a modified path.
    await fs.writeFile(sourcePath, modifiedContent)
  })

  afterEach(async function () {
    await fs.remove(repoPath).catch(() => {})
    await fs.remove(patchPath).catch(() => {})
  })

  test('writes patches normally when no plaster filter is provided', async () => {
    const { outdatedPlasterPaths: errors } = await updatePatches(
      repoPath,
      patchPath,
      [],
    )
    expect(errors).toEqual([])
    const patchFile = path.join(patchPath, sourceName + '.patch')
    expect(await fs.pathExists(patchFile)).toBe(true)
  })

  test('does not overwrite an up-to-date plaster-managed patch and reports no error', async () => {
    // Pre-generate the patch the way plaster would (it owns this file).
    const patchFilename = await writePatchAsPlaster(
      repoPath,
      patchPath,
      sourceName,
    )
    const patchFile = path.join(patchPath, patchFilename)
    const before = await fs.readFile(patchFile, 'utf-8')

    const { outdatedPlasterPaths: errors } = await updatePatches(
      repoPath,
      patchPath,
      [],
      undefined,
      [],
      (p) => p === sourceName,
    )

    expect(errors).toEqual([])
    // Patch left untouched.
    expect(await fs.readFile(patchFile, 'utf-8')).toBe(before)
  })

  test('reports an error and does not overwrite when a plaster-managed patch is out of date', async () => {
    // Write a stale/wrong patch on disk to simulate drift.
    const patchFilename = sourceName + '.patch'
    const patchFile = path.join(patchPath, patchFilename)
    const stale = 'this is not the right patch\n'
    await fs.writeFile(patchFile, stale)

    const { outdatedPlasterPaths: errors } = await updatePatches(
      repoPath,
      patchPath,
      [],
      undefined,
      [],
      (p) => p === sourceName,
    )

    // The lib reports the raw repo-relative path; the caller formats the
    // user-facing message (including the rewrite/ path).
    expect(errors).toEqual([sourceName])
    // Plaster owns the patch: update_patches must not overwrite it.
    expect(await fs.readFile(patchFile, 'utf-8')).toBe(stale)
  })

  test('writes a plaster-managed patch as plaster would without the filter', async () => {
    // As under `--no-plaster-check`: the newline added at the end of a file
    // that lacked one has to be in the patch, byte for byte as plaster has it.
    await fs.writeFile(sourcePath, 'list =\n    []')
    await runGit(repoPath, ['commit', '-am', 'no trailing newline'])
    await fs.writeFile(sourcePath, 'list =\n    []\nlist += extra')
    const expected = await fs.readFile(
      path.join(
        patchPath,
        await writePatchAsPlaster(repoPath, patchPath, sourceName),
      ),
      'utf-8',
    )
    const patchFile = path.join(patchPath, sourceName + '.patch')
    await fs.writeFile(patchFile, 'stale\n')

    const { outdatedPlasterPaths: errors } = await updatePatches(
      repoPath,
      patchPath,
      [],
    )

    expect(errors).toEqual([])
    const patch = await fs.readFile(patchFile, 'utf-8')
    expect(patch).toBe(expected)
    expect(patch).toContain('-    []\n\\ No newline at end of file\n')
  })

  test('reports the given files that are not modified', async () => {
    const { unmatchedFiles } = await updatePatches(repoPath, patchPath, [
      sourceName,
      'front_end/missing.ts',
    ])

    expect(unmatchedFiles).toEqual(['front_end/missing.ts'])
    expect(
      await fs.pathExists(path.join(patchPath, sourceName + '.patch')),
    ).toBe(true)
  })

  test('reports no unmatched files when updating everything', async () => {
    const { unmatchedFiles } = await updatePatches(repoPath, patchPath, [])

    expect(unmatchedFiles).toEqual([])
  })

  test('reports an error when a plaster-managed patch is missing', async () => {
    const { outdatedPlasterPaths: errors } = await updatePatches(
      repoPath,
      patchPath,
      [],
      undefined,
      [],
      (p) => p === sourceName,
    )

    expect(errors).toEqual([sourceName])
    // No patch file was created for the plaster-managed source.
    expect(
      await fs.pathExists(path.join(patchPath, sourceName + '.patch')),
    ).toBe(false)
  })
})

describe('updatePatches diff pins', function () {
  let repoPath, patchPath

  beforeEach(async function () {
    patchPath = await fs.mkdtemp(
      path.join(os.tmpdir(), dirPrefixTmp + 'pins-patches-'),
    )
    repoPath = await fs.mkdtemp(
      path.join(os.tmpdir(), dirPrefixTmp + 'pins-repo-'),
    )

    await runGit(repoPath, ['init'])
    await runGit(repoPath, ['config', 'user.email', 'unittests@local'])
    await runGit(repoPath, ['config', 'user.name', 'Unit Tests'])
    await runGit(repoPath, ['config', 'commit.gpgsign', 'false'])
  })

  afterEach(async function () {
    jest.restoreAllMocks()
    await fs.remove(repoPath).catch(() => {})
    await fs.remove(patchPath).catch(() => {})
  })

  // The args a single-file `git diff` call passes to `util.runAsync`, i.e. a
  // call whose args start with the pinning `-c` options and end in 'diff'.
  function findSingleDiffCallArgs(spy) {
    return spy.mock.calls
      .map(([, args]) => args)
      .find((args) => args.includes('diff') && args.includes('--full-index'))
  }

  // The options object (including `env`) for that same call.
  function findSingleDiffCallOptions(spy) {
    return spy.mock.calls.find(
      ([, args]) => args.includes('diff') && args.includes('--full-index'),
    )[2]
  }

  test('pins diff.algorithm and core.attributesFile for a text file', async () => {
    const textPath = path.join(repoPath, 'source.cc')
    await fs.writeFile(textPath, 'line one\nline two\n')
    await runGit(repoPath, ['add', '.'])
    await runGit(repoPath, ['commit', '-m', 'initial'])
    await fs.writeFile(textPath, 'line one\nline two modified\n')

    const spy = jest.spyOn(util, 'runAsync')
    await updatePatches(repoPath, patchPath, [])

    const diffArgs = findSingleDiffCallArgs(spy)
    expect(diffArgs).toContain('diff.algorithm=histogram')
    expect(diffArgs.some((arg) => arg.startsWith('core.attributesFile='))).toBe(
      true,
    )

    const diffOptions = findSingleDiffCallOptions(spy)
    expect(diffOptions.env.GIT_ATTR_NOSYSTEM).toBe('1')
    expect(diffOptions.env.GIT_CONFIG_GLOBAL).toBe('/dev/null')
    expect(diffOptions.env.GIT_CONFIG_NOSYSTEM).toBe('1')
  })

  test('skips the attributesFile pin for a binary file, keeping it a binary diff', async () => {
    const binaryPath = path.join(repoPath, 'image.bin')
    await fs.writeFile(binaryPath, Buffer.from([0, 1, 2, 0, 3, 4]))
    await runGit(repoPath, ['add', '.'])
    await runGit(repoPath, ['commit', '-m', 'initial'])
    await fs.writeFile(binaryPath, Buffer.from([0, 1, 2, 0, 3, 4, 5, 6]))

    const spy = jest.spyOn(util, 'runAsync')
    await updatePatches(repoPath, patchPath, [])

    const diffArgs = findSingleDiffCallArgs(spy)
    expect(diffArgs).toContain('diff.algorithm=histogram')
    expect(diffArgs.some((arg) => arg.startsWith('core.attributesFile='))).toBe(
      false,
    )

    const patchContents = await fs.readFile(
      path.join(patchPath, 'image.bin.patch'),
      'utf-8',
    )
    expect(patchContents).toContain('Binary files')
  })
})

describe('exclusionsFilter', function () {
  test('excludes paths a + line matches, by path, prefix or suffix', () => {
    const filter = exclusionsFilter(
      ['+chrome/VERSION', '+chrome/app/theme/default/*', '+*.png'].join('\n'),
    )
    expect(filter('chrome/VERSION')).toBe(false)
    expect(filter('chrome/app/theme/default/icon.svg')).toBe(false)
    expect(filter('ui/icon.png')).toBe(false)
    expect(filter('chrome/browser/foo.cc')).toBe(true)
    expect(filter('chrome/VERSION.txt')).toBe(true)
  })

  test('keeps paths a - line matches, wherever the + line is', () => {
    const contents = ['-chrome/app/theme/theme_resources.grd', '+*.grd']
    for (const lines of [contents, [...contents].reverse()]) {
      const filter = exclusionsFilter(lines.join('\n'))
      expect(filter('chrome/app/theme/theme_resources.grd')).toBe(true)
      expect(filter('chrome/app/chromium_strings.grd')).toBe(false)
    }
  })

  test('ignores comments and blank lines', () => {
    const filter = exclusionsFilter(
      ['# A comment', '', '+*.xtb  # trailing comment', '   '].join('\n'),
    )
    expect(filter('chrome/app/resources/x.xtb')).toBe(false)
    expect(filter('chrome/app/resources/x.grd')).toBe(true)
  })

  test('never gives an empty path a patch', () => {
    expect(exclusionsFilter('')('')).toBe(false)
  })

  test('refuses a line without a + or -', () => {
    expect(() => exclusionsFilter('+*.png\n*.svg')).toThrow(
      'Exclusions line 2 must start with + or -: *.svg',
    )
  })

  test("reads brave's exclusions file", async () => {
    const filter = exclusionsFilter(
      await fs.readFile(
        path.join(
          rootDir,
          'src',
          'brave',
          'build',
          'update_patches_exclusions.cfg',
        ),
        'utf-8',
      ),
    )
    expect(filter('chrome/app/theme/theme_resources.grd')).toBe(true)
    expect(filter('chrome/app/chromium_strings.grd')).toBe(false)
    expect(filter('chrome/VERSION')).toBe(false)
  })
})
