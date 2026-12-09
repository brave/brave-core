// Copyright (c) 2017 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import path from 'node:path'
import fs from 'fs-extra'
import * as Log from './log.ts'
import rootDir from './rootDir.ts'
import util from './util.ts'

const desiredReplacementSeparator = '-'
const patchExtension = '.patch'

// A shared git attributes file used by plaster to make the patch output
// reproducible across machines.
const PLASTER_GITATTRIBUTES_PATH = path.join(
  rootDir,
  'src',
  'brave',
  'tools',
  'cr',
  'plaster_gitattributes',
)

type PathFilter = (file: string) => boolean

/**
 * Gets a list of modified files in a git repo
 * @param gitRepoPath The repository to get modified files from
 * @param filter Filter function for file paths to include or exclude (all included by default)
 * @param onlyFiles If not empty, only modified paths for these files will be considered.
 */
async function getModifiedPaths(
  gitRepoPath: string,
  filter?: PathFilter,
  onlyFiles?: string[],
): Promise<{ paths: string[]; binaryPaths: Set<string> }> {
  const onlyFilesSet = new Set(onlyFiles)
  const modifiedDiffArgs = [
    'diff',
    '--ignore-submodules',
    '--diff-filter=M',
    '--numstat',
  ]
  const cmdOutput = await util.runAsync('git', modifiedDiffArgs, {
    cwd: gitRepoPath,
    verbose: false,
  })
  // `--numstat` has two formats: "-\t-\t<path>" for a binary file, and
  // "<added>\t<removed>\t<path>" otherwise. We store the binary paths in its
  // own set, so we skip them for output reproducibility.
  const binaryPaths = new Set<string>()
  const paths = cmdOutput
    .split('\n')
    .filter((s) => s)
    .map((line) => {
      const [added, removed, filePath] = line.split('\t') as [
        string,
        string,
        string,
      ]
      if (added === '-' && removed === '-') {
        binaryPaths.add(filePath)
      }
      return filePath
    })
    .filter((s) => (onlyFilesSet.size ? onlyFilesSet.has(s) : true))
    .filter(filter ?? (() => true))
  return { paths, binaryPaths }
}

/**
 * Generates per-file patch files for the modified paths.
 *
 * Write the updated version of each patch file to disk. This is very
 * straightforward for most files, but plaster-managed get skipped if filters
 * are provided.
 *
 * @param modifiedPaths Repo-relative paths of modified files
 * @param gitRepoPath The repository to diff against
 * @param patchDirPath Directory to write .patch files to
 * @param plasterPathFilter Returns true if a repo path's patch is owned by a
 *   plaster file
 * @param binaryPaths Repo-relative paths, that are binary files, which we do
 *   not want to use the plaster attributes for reproducibility.
 * @returns `outdatedPlasterPaths` lists the repo-relative paths of
 *   plaster-managed sources whose patch is different.
 */
async function writePatchFiles(
  modifiedPaths: string[],
  gitRepoPath: string,
  patchDirPath: string,
  plasterPathFilter?: PathFilter,
  binaryPaths: Set<string> = new Set(),
): Promise<{ patchFilenames: string[]; outdatedPlasterPaths: string[] }> {
  // replacing forward slashes and adding the patch extension to get nice filenames
  // since git on Windows doesn't use backslashes, this is sufficient
  const patchFilenames = modifiedPaths.map(
    (s) => s.replace(/\//g, desiredReplacementSeparator) + patchExtension,
  )

  // When splitting one large diff into a per-file diff, there are a few ways
  // you can go about it. Because different files can have the same name
  // (by being located in different directories), you need to avoid collisions.
  // Mirroring the directory structure seems undesirable.
  // Prefixing with numbers works but is O(n) volatile for O(1) additions
  // We choose here to flatten the directory structure by replacing separators
  // In practice this will avoid collisions. Should a pathological case ever
  // appear, you can quickly patch this by changing the separator, even
  // to something longer

  if (modifiedPaths.length) {
    await fs.ensureDir(patchDirPath)
  }

  const outdatedPlasterPaths: string[] = []
  const writeTotal = modifiedPaths.filter(
    (old) => !(plasterPathFilter?.(old) ?? false),
  ).length

  let writeOpsDoneCount = 0
  let writePatchOps = modifiedPaths.map(async (old) => {
    const patchFilename =
      old.replace(/\//g, desiredReplacementSeparator) + patchExtension
    const patchFilePath = path.join(patchDirPath, patchFilename)
    const isPlasterManaged = plasterPathFilter?.(old) ?? false

    // Pinning the diff algorithm so we get the same output across machines.
    const gitConfigArgs = ['-c', 'diff.algorithm=histogram']
    if (!binaryPaths.has(old)) {
      gitConfigArgs.push(
        '-c',
        `core.attributesFile=${PLASTER_GITATTRIBUTES_PATH}`,
      )
    }
    const singleDiffArgs = [
      ...gitConfigArgs,
      'diff',
      '--no-ext-diff',
      '--src-prefix=a/',
      '--dst-prefix=b/',
      '--default-prefix',
      '--full-index',
      // No `--ignore-space-at-eol`, as in plaster: it hides a newline added at
      // the end of a file, which `git apply` then glues onto the last line.
      old,
    ]
    // Cancelling global git settings to make sure we get reproducible output
    // across machines, as there are certain diff tools that can mangle the
    // diffs.
    const patchContents = await util.runAsync('git', singleDiffArgs, {
      cwd: gitRepoPath,
      verbose: false,
      env: {
        ...process.env,
        GIT_ATTR_NOSYSTEM: '1',
        GIT_CONFIG_GLOBAL: '/dev/null',
        GIT_CONFIG_NOSYSTEM: '1',
      },
    })

    if (isPlasterManaged) {
      // Plaster-owned patches are supposed to be generated by plaster. If we've
      // reached this block, it means we do not want to generate a patch that
      // should be handled by plaster.
      let existingContents: string | null = null
      try {
        existingContents = await fs.readFile(patchFilePath, 'utf-8')
      } catch (err) {
        if (err.code !== 'ENOENT') {
          throw err
        }
      }
      if (existingContents !== patchContents) {
        outdatedPlasterPaths.push(old)
      }
      return
    }

    await fs.writeFile(patchFilePath, patchContents)

    writeOpsDoneCount++
    const logRepoName = path.basename(gitRepoPath)
    Log.detail(
      `updatePatches [${logRepoName}] wrote ${writeOpsDoneCount} / ${writeTotal}: ${patchFilename}`,
    )
  })

  await Promise.all(writePatchOps)
  return { patchFilenames, outdatedPlasterPaths }
}

const readDirPromise = (pathName: string): Promise<string[]> =>
  new Promise((resolve, reject) =>
    fs.readdir(pathName, (err, fileList) => {
      if (err) {
        return reject(err)
      }
      return resolve(fileList)
    }),
  )

async function removeStalePatchFiles(
  patchFilenames: string[],
  patchDirPath: string,
  keepPatchFilenames: string[],
): Promise<void> {
  // grab every existing patch file in the dir (at this point, patchfiles for now-unmodified files live on)
  let existingPathFilenames: string[]
  try {
    existingPathFilenames = ((await readDirPromise(patchDirPath)) || []).filter(
      (s) => s.endsWith('.patch'),
    )
  } catch (err) {
    if (err.code === 'ENOENT') {
      console.log(`Path at ${patchDirPath} does not exist.`)
      return
    }
    throw err
  }

  // Subtract to find which patchfiles no longer have diffs, yet still exist
  const validFilenames = patchFilenames.concat(keepPatchFilenames)
  const toRemoveFilenames = existingPathFilenames.filter(
    (x) => !validFilenames.includes(x),
  )

  // regular rm patchfiles whose target is no longer modified
  let removedProgress = 0
  for (const filename of toRemoveFilenames) {
    const fullPath = path.join(patchDirPath, filename)
    fs.removeSync(fullPath)
    removedProgress++
    Log.detail(
      `updatePatches *REMOVED* ${removedProgress}/${toRemoveFilenames.length}: ${filename}`,
    )
  }
}

/**
 * Detects modifications to a git repo and creates or updates patch files for each modified file.
 * Removes patch files which are no longer relevant.
 *
 * @param gitRepoPath Repo path to look for changes
 * @param patchDirPath Directory to keep .patch files in
 * @param onlyFiles If specified, only patches for these files will be updated.
 * @param repoPathFilter Filter function for repo file paths to include or exclude (all included by default)
 * @param keepPatchFilenames Patch filenames to never delete
 * @param plasterPathFilter Returns true for repo paths whose patch is owned by
 *   a plaster file. Those patches are not written here; their path is returned
 *   for each one that is different.
 * @returns `outdatedPlasterPaths` lists the repo-relative paths of
 *   plaster-managed patches that are different and must be regenerated with
 *   plaster. `unmatchedFiles` lists the `onlyFiles` that are not modified paths
 *   to write a patch for.
 */
async function updatePatches(
  gitRepoPath: string,
  patchDirPath: string,
  onlyFiles?: string[],
  repoPathFilter?: PathFilter,
  keepPatchFilenames: string[] = [],
  plasterPathFilter?: PathFilter,
): Promise<{ outdatedPlasterPaths: string[]; unmatchedFiles: string[] }> {
  const { paths: modifiedPaths, binaryPaths } = await getModifiedPaths(
    gitRepoPath,
    repoPathFilter,
    onlyFiles,
  )
  const unmatchedFiles = (onlyFiles ?? []).filter(
    (file) => !modifiedPaths.includes(file),
  )
  const { patchFilenames, outdatedPlasterPaths } = await writePatchFiles(
    modifiedPaths,
    gitRepoPath,
    patchDirPath,
    plasterPathFilter,
    binaryPaths,
  )
  // We only remove stale patch files if we're updating everything.
  if (onlyFiles && onlyFiles.length === 0) {
    await removeStalePatchFiles(
      patchFilenames,
      patchDirPath,
      keepPatchFilenames,
    )
  }
  return { outdatedPlasterPaths, unmatchedFiles }
}

/**
 * A matcher for one exclusions pattern: a path, a `<prefix>*` or a
 * `*<suffix>`.
 */
function exclusionPatternMatcher(pattern: string): PathFilter {
  if (pattern.startsWith('*')) {
    const suffix = pattern.slice(1)
    return (s) => s.endsWith(suffix)
  }
  if (pattern.endsWith('*')) {
    const prefix = pattern.slice(0, -1)
    return (s) => s.startsWith(prefix)
  }
  return (s) => s === pattern
}

/**
 * Builds the path filter of an exclusions file's contents. Each line is
 * `+<pattern>`, excluding the paths it matches from patches, or
 * `-<pattern>`, keeping the paths it matches in them whichever `+` line also
 * matches. `#` starts a comment.
 *
 * @returns Whether a path gets a patch.
 */
export function exclusionsFilter(contents: string): PathFilter {
  const excluded: PathFilter[] = []
  const kept: PathFilter[] = []
  for (const [index, line] of contents.split('\n').entries()) {
    const entry = (line.split('#')[0] ?? '').trim()
    if (entry.length === 0) {
      continue
    }
    const sign = entry[0]
    if (sign !== '+' && sign !== '-') {
      throw new Error(
        `Exclusions line ${index + 1} must start with + or -: ${entry}`,
      )
    }
    const matcher = exclusionPatternMatcher(entry.slice(1).trim())
    if (sign === '+') {
      excluded.push(matcher)
    } else {
      kept.push(matcher)
    }
  }
  return (s) =>
    s.length > 0
    && (kept.some((matches) => matches(s))
      || !excluded.some((matches) => matches(s)))
}

export default updatePatches
