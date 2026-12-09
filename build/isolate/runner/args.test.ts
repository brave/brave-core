// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import assert from 'node:assert/strict'
import { describe, it } from 'node:test'
import { parseRunnerArgs } from './args.ts'

describe('parseRunnerArgs', () => {
  it('parses --manifest and extra args without --suite', () => {
    assert.deepEqual(
      parseRunnerArgs([
        '--manifest',
        'manifest.json',
        '--gtest_filter=A.*',
        '--jobs',
        '4',
        'positional',
      ]),
      {
        manifestFile: 'manifest.json',
        suite: undefined,
        extraArgs: ['--gtest_filter=A.*', '--jobs', '4', 'positional'],
      },
    )
    assert.deepEqual(parseRunnerArgs(['--manifest=manifest.json', '--extra']), {
      manifestFile: 'manifest.json',
      suite: undefined,
      extraArgs: ['--extra'],
    })
  })

  it('extracts --suite and strips it from extraArgs', () => {
    assert.deepEqual(
      parseRunnerArgs([
        '--manifest',
        'manifest.json',
        '--gtest_filter=A.*',
        '--suite',
        'foo',
        '--jobs',
        '4',
      ]),
      {
        manifestFile: 'manifest.json',
        suite: 'foo',
        extraArgs: ['--gtest_filter=A.*', '--jobs', '4'],
      },
    )
    assert.deepEqual(
      parseRunnerArgs(['--manifest=manifest.json', '--suite=foo', '--extra']),
      {
        manifestFile: 'manifest.json',
        suite: 'foo',
        extraArgs: ['--extra'],
      },
    )
  })

  it('uses -- to separate runner args from test args', () => {
    assert.deepEqual(
      parseRunnerArgs([
        '--manifest',
        'manifest.json',
        '--suite',
        'foo',
        '--',
        '--suite',
        'bar',
        '--manifest',
        'other.json',
      ]),
      {
        manifestFile: 'manifest.json',
        suite: 'foo',
        extraArgs: ['--suite', 'bar', '--manifest', 'other.json'],
      },
    )
    assert.deepEqual(
      parseRunnerArgs([
        '--manifest',
        'manifest.json',
        '--',
        '--gtest_filter=A.*',
      ]),
      {
        manifestFile: 'manifest.json',
        suite: undefined,
        extraArgs: ['--gtest_filter=A.*'],
      },
    )
  })

  it('leaves manifestFile undefined when --manifest is omitted', () => {
    assert.deepEqual(parseRunnerArgs([]), {
      manifestFile: undefined,
      suite: undefined,
      extraArgs: [],
    })
    assert.deepEqual(parseRunnerArgs(['--suite', 'foo', '--extra']), {
      manifestFile: undefined,
      suite: 'foo',
      extraArgs: ['--extra'],
    })
    assert.deepEqual(parseRunnerArgs(['--', '--manifest', 'other.json']), {
      manifestFile: undefined,
      suite: undefined,
      extraArgs: ['--manifest', 'other.json'],
    })
  })

  it('throws when --manifest or --suite is invalid or duplicated', () => {
    assert.throws(
      () => parseRunnerArgs(['--manifest', 'manifest.json', '--suite']),
      /Option '--suite' requires a value/,
    )
    assert.throws(
      () => parseRunnerArgs(['--manifest', 'manifest.json', '--suite=']),
      /Option '--suite' requires a value/,
    )
    assert.throws(
      () => parseRunnerArgs(['--manifest', 'manifest.json', '--suite', '']),
      /Option '--suite' requires a value/,
    )
    assert.throws(
      () =>
        parseRunnerArgs([
          '--manifest',
          'manifest.json',
          '--suite',
          'a',
          '--suite',
          'b',
        ]),
      /Option '--suite' may only be specified once/,
    )
    assert.throws(
      () =>
        parseRunnerArgs([
          '--manifest',
          'manifest.json',
          '--manifest',
          'other.json',
        ]),
      /Option '--manifest' may only be specified once/,
    )
    assert.throws(
      () => parseRunnerArgs(['--manifest']),
      /Option '--manifest' requires a value/,
    )
    assert.throws(
      () => parseRunnerArgs(['--manifest=']),
      /Option '--manifest' requires a value/,
    )
  })
})
