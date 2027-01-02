// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The isolate manifest, written by build/isolate/generator.

import fs from 'node:fs'
import path from 'node:path'

export const MANIFEST_FILE_NAME = 'manifest.json'

export type IsolateSuite = {
  name: string
  // Directory to run the suite from. Relative to the manifest file in the
  // JSON; readManifest() resolves it.
  cwd: string
  // Test executable, relative to `cwd`.
  binary: string
  args: string[]
  // Environment variables to set when they are unset or empty.
  envDefaults: Record<string, string>
}

export type IsolateManifest = {
  suites: IsolateSuite[]
  // Maps test group names (from <out_dir>/<group>.json) to the suite names in
  // `suites` that belong to them.
  groups?: Record<string, string[]>
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

function isString(value: unknown): value is string {
  return typeof value === 'string'
}

function isStringArray(value: unknown): value is string[] {
  return Array.isArray(value) && value.every(isString)
}

function isRecordOf<T>(
  value: unknown,
  isValue: (v: unknown) => v is T,
): value is Record<string, T> {
  return isRecord(value) && Object.values(value).every(isValue)
}

function isSuite(value: unknown): value is IsolateSuite {
  return (
    isRecord(value)
    && isString(value.name)
    && isString(value.cwd)
    && isString(value.binary)
    && isStringArray(value.args)
    && isRecordOf(value.envDefaults, isString)
  )
}

export function parseManifest(json: string): IsolateManifest {
  const manifest: unknown = JSON.parse(json)
  if (
    !isRecord(manifest)
    || !Array.isArray(manifest.suites)
    || !manifest.suites.every(isSuite)
  ) {
    throw new Error('Malformed isolate manifest suites')
  }
  if (manifest.groups !== undefined) {
    if (!isRecordOf(manifest.groups, isStringArray)) {
      throw new Error('Malformed isolate manifest groups')
    }
    const suiteNames = new Set(manifest.suites.map((suite) => suite.name))
    const hasInvalidGroup = Object.values(manifest.groups).some(
      (members) =>
        members.length === 0 || members.some((name) => !suiteNames.has(name)),
    )
    if (hasInvalidGroup) {
      throw new Error('Malformed isolate manifest groups')
    }
    return { suites: manifest.suites, groups: manifest.groups }
  }
  return { suites: manifest.suites }
}

export function readManifest(file: string): IsolateManifest {
  const manifest = parseManifest(fs.readFileSync(file, 'utf8'))
  const manifestDir = path.dirname(file)
  return {
    ...manifest,
    suites: manifest.suites.map((suite) => ({
      ...suite,
      cwd: path.resolve(manifestDir, suite.cwd),
    })),
  }
}

export function selectSuites(
  manifest: IsolateManifest,
  suiteName?: string,
): IsolateSuite[] {
  if (suiteName === undefined) {
    return manifest.suites
  }
  const directMatch = manifest.suites.find((suite) => suite.name === suiteName)
  if (directMatch) {
    return [directMatch]
  }
  const group =
    manifest.groups && Object.hasOwn(manifest.groups, suiteName)
      ? manifest.groups[suiteName]
      : undefined
  if (group !== undefined) {
    if (group.length === 0) {
      throw new Error(`Group ${suiteName} has no suites`)
    }
    const byName = new Map(manifest.suites.map((suite) => [suite.name, suite]))
    const selected: IsolateSuite[] = []
    const missing: string[] = []
    for (const name of group) {
      const suite = byName.get(name)
      if (suite) {
        selected.push(suite)
      } else {
        missing.push(name)
      }
    }
    if (missing.length > 0) {
      throw new Error(
        `Group ${suiteName} references unknown suites: ${missing.join(', ')}`,
      )
    }
    return selected
  }
  const available = [
    ...new Set([
      ...manifest.suites.map((s) => s.name),
      ...Object.keys(manifest.groups ?? {}),
    ]),
  ].join(', ')
  throw new Error(
    `Unknown suite: ${suiteName}`
      + (available ? ` (available: ${available})` : ''),
  )
}
