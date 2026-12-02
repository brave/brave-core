// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { parseArgs } from 'node:util'

const USAGE =
  'Usage: node runner.ts --manifest <manifest.json> [--suite <name>] [--] [extra test args...]'

export type RunnerArgs = {
  manifestFile: string
  suite?: string | undefined
  extraArgs: string[]
}

const OPTIONS = {
  manifest: { type: 'string' },
  suite: { type: 'string' },
} as const

type RunnerOption = keyof typeof OPTIONS

function isRunnerOption(name: string): name is RunnerOption {
  return Object.hasOwn(OPTIONS, name)
}

export function parseRunnerArgs(argv: string[]): RunnerArgs {
  const parsed = parseArgs({
    args: argv,
    options: OPTIONS,
    strict: false,
    allowPositionals: true,
    tokens: true,
  })

  const values: Partial<Record<RunnerOption, string>> = {}
  const consumed = new Set<number>()
  for (const token of parsed.tokens) {
    if (token.kind === 'option-terminator') {
      consumed.add(token.index)
      break
    }
    if (token.kind !== 'option' || !isRunnerOption(token.name)) {
      continue
    }
    if (!token.value) {
      throw new Error(`Option '--${token.name}' requires a value`)
    }
    if (values[token.name] !== undefined) {
      throw new Error(`Option '--${token.name}' may only be specified once`)
    }
    values[token.name] = token.value
    consumed.add(token.index)
    if (!token.inlineValue) {
      consumed.add(token.index + 1)
    }
  }

  if (values.manifest === undefined) {
    throw new Error(USAGE)
  }

  return {
    manifestFile: values.manifest,
    suite: values.suite,
    extraArgs: argv.filter((_, index) => !consumed.has(index)),
  }
}
