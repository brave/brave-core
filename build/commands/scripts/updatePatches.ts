// Copyright (c) 2019 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import fs from 'node:fs'
import { glob } from 'node:fs/promises'
import path from 'node:path'
import * as buildOptions from '../lib/buildOptions.ts'
import config from '../lib/config.ts'
import {
  getPatchedRepositories,
  joinSourcePath,
  type PatchedRepository,
  splitSourcePath,
} from '../lib/repositories.ts'
import updatePatches, { exclusionsFilter } from '../lib/updatePatches.ts'

type PathFilter = (file: string) => boolean

function loadChromiumPathFilter(filePath: string): PathFilter {
  return exclusionsFilter(fs.readFileSync(filePath, 'utf-8'))
}

// Extension of plaster files under `rewrite/`. Keep in sync with
// `PLASTER_EXTENSION` in tools/cr/plaster.py.
const plasterExtension = '.yaml'

// A file that when present indicates that we are doing a lift with brockit.
const versionUpgradeFile = '.version_upgrade'

// Builds, per repository, a predicate that tells whether one of its source
// paths has its patch managed by a plaster file. In such case
// `update_patches` by-default skips the given patch.
async function loadPlasterPathFilters(
  repositories: PatchedRepository[],
  rewriteDir: string,
): Promise<(repo: PatchedRepository) => PathFilter> {
  // Keyed by label, the name a repository is identified by, so nothing here
  // has to know how its path is spelled.
  const managedSources = new Map<string, Set<string>>(
    repositories.map((repo) => [repo.label, new Set<string>()]),
  )
  const sourcesFor = (repo: PatchedRepository): Set<string> =>
    managedSources.get(repo.label) ?? new Set()

  // The second pattern matches plaster files whose name starts with a dot (e.g.
  // a plaster for a dotfile like `.rustfmt.toml.yaml`); glob's `*` skips
  // leading dots.
  const patterns = [`**/*${plasterExtension}`, `**/.*${plasterExtension}`]
  for await (const file of glob(patterns, { cwd: rewriteDir })) {
    // `<source>.yaml` -> `<source>`, normalized to posix separators so it
    // matches the paths reported by git.
    const source = file
      .split(path.sep)
      .join('/')
      .slice(0, -plasterExtension.length)
    // The path is relative to `src/`, so its leading directories name the
    // repository holding the source, exactly as plaster resolves it.
    const split = splitSourcePath(repositories, source)
    sourcesFor(split.repository).add(split.relativePath)
  }

  return (repo) => {
    const sources = sourcesFor(repo)
    return (s) => sources.has(s)
  }
}

export default async function RunCommand(
  filePaths: string[],
  options: buildOptions.BuildDirOptions & { plasterCheck?: boolean },
): Promise<void> {
  config.update(options)

  const repositories = getPatchedRepositories()
  const chromiumPathFilter = loadChromiumPathFilter(
    path.join(config.braveCoreDir, 'build', 'update_patches_exclusions.cfg'),
  )

  // Plaster is passed a filter per repository it supports, since a plaster
  // file's patch has to be left to plaster wherever that patch lives.
  //
  // The filter is skipped when a brockit lift is in progress, or when
  // `--no-plaster-check` is passed, as in both cases we want update_patches to
  // regenerate plaster-managed patches like any other patch.
  const duringBrockitLift = fs.existsSync(
    path.join(config.braveCoreDir, versionUpgradeFile),
  )
  const noPlasterCheckFlag = options.plasterCheck === false

  // Warn when the check is disabled implicitly by a detected brockit lift, as
  // opposed to the user explicitly asking for it via `--no-plaster-check`.
  if (duringBrockitLift && !noPlasterCheckFlag) {
    console.warn(
      `Warning: a brockit lift is in progress (${versionUpgradeFile} present). `
        + 'Enabling `--no-plaster-check` to prevent plaster checks.',
    )
  }

  const skipPlasterCheck = duringBrockitLift || noPlasterCheckFlag
  const plasterPathFilterFor = skipPlasterCheck
    ? () => undefined
    : await loadPlasterPathFilters(
        repositories,
        path.join(config.braveCoreDir, 'rewrite'),
      )

  // The given paths are relative to `src/`, as plaster takes them, so each one
  // goes to the repository holding it, as a path within that repository.
  const filesByRepository = new Map<string, string[]>()
  for (const filePath of filePaths) {
    const { repository, relativePath } = splitSourcePath(repositories, filePath)
    filesByRepository.set(repository.label, [
      ...(filesByRepository.get(repository.label) ?? []),
      relativePath,
    ])
  }

  // Every repository is updated the same way, from the directories the
  // repositories module resolves for it. Only chromium carries the exclusions
  // filter, the other repositories having no paths to exclude.
  Promise.all(
    repositories.map(async (repo) => {
      // No given paths means every repository is updated; otherwise only the
      // ones that hold some.
      const onlyFiles =
        filePaths.length === 0 ? [] : filesByRepository.get(repo.label)
      if (onlyFiles === undefined) {
        return { outdatedPlasterPaths: [], unmatchedFiles: [] }
      }
      const { outdatedPlasterPaths, unmatchedFiles } = await updatePatches(
        repo.path,
        repo.patchDir,
        onlyFiles,
        repo.isChromium ? chromiumPathFilter : undefined,
        [],
        plasterPathFilterFor(repo),
      )
      // Reported paths are repository-relative, so they are named the way
      // the checkout sees them, which is how the plaster file that owns
      // each one is found under `rewrite/`.
      return {
        outdatedPlasterPaths: outdatedPlasterPaths.map((source) =>
          joinSourcePath(repo, source),
        ),
        unmatchedFiles: unmatchedFiles.map((source) =>
          joinSourcePath(repo, source),
        ),
      }
    }),
  )
    .then((results) => {
      const unmatchedFiles = results.flatMap((r) => r.unmatchedFiles)
      if (unmatchedFiles.length) {
        console.error('\nNo modified file to write a patch for:')
        for (const source of unmatchedFiles) {
          console.error(`  - ${source}`)
        }
        process.exitCode = 1
      }
      const outdatedPlasterPaths = results
        .flatMap((r) => r.outdatedPlasterPaths)
        .filter(Boolean)
      if (outdatedPlasterPaths.length) {
        console.error('\nPlaster patches that could not be updated:')
        for (const source of outdatedPlasterPaths) {
          console.error(
            `  - ${source} (managed by rewrite/${source}${plasterExtension})`,
          )
        }
        console.error("\nRun 'tools/cr/plaster.py apply' to regenerate them.")
        process.exitCode = 1
      }
      console.log('Done.')
    })
    .catch((err) => {
      console.error('Error updating patch files:')
      console.error(err)
      process.exitCode = 1
    })
}
