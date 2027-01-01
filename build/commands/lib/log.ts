// Copyright (c) 2019 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import os from 'node:os'
import { styleText } from 'node:util'
import logUpdate from 'log-update'
import tsm from 'teamcity-service-messages'
import { activeAiAgentEnvVars, isTeamcity } from './ciDetect.ts'

export let divider: string
function setLineLength() {
  divider = Array(process.stdout.columns || 32).join('-')
}
setLineLength()
process.stdout.on('resize', setLineLength)

function progressStyle(text: string) {
  return styleText(['bold', 'inverse'], text)
}
function statusStyle(text: string) {
  return styleText(['green', 'italic'], text)
}
function warningStyle(text: string) {
  return styleText(['black', 'bgYellow'], text, { stream: process.stderr })
}
function errorStyle(text: string) {
  return styleText('red', text, { stream: process.stderr })
}

function cmdDirStyle(text: string) {
  return styleText('blue', text)
}
function cmdCmdStyle(text: string) {
  return styleText('green', text)
}
function cmdArrowStyle(text: string) {
  return styleText('magenta', text)
}

// Track Teamcity progress scopes and finish them on unexpected exit.
const progressScopes: string[] = []

if (isTeamcity) {
  tsm.autoFlowId = false
  // Ensure that the output is not buffered when using Teamcity Service
  // Messages. If it is buffered, console.log() output may not display in
  // real-time, leading to a mix-up of service messages and external process
  // outputs.
  //
  // This is a known Node.js fix for issues caused by *Sync functions blocking
  // the event loop. Ideally, we should switch to async/await and wait for the
  // "drain" event.
  // @ts-ignore
  process.stdout._handle.setBlocking(true)
  // @ts-ignore
  process.stderr._handle.setBlocking(true)

  process.on('exit', () => {
    while (progressScopes.length) {
      tsm.blockClosed({ name: progressScopes.pop()! })
    }
  })
}

// As Python's `logging` levels: only messages at or above the level are
// printed. TeamCity blocks are kept at any level, to keep the build log
// structured.
export const Level = {
  DETAIL: 10,
  INFO: 20,
  WARNING: 30,
  ERROR: 40,
} as const
export type Level = (typeof Level)[keyof typeof Level]

let level: Level = Level.DETAIL

export function isEnabledFor(messageLevel: Level) {
  return messageLevel >= level
}

export function progressStart(message: string) {
  if (isTeamcity) {
    tsm.blockOpened({ name: message })
    progressScopes.push(message)
  } else if (isEnabledFor(Level.DETAIL)) {
    console.log(progressStyle(`${message}...`))
  }
}

export function progressFinish(message: string) {
  if (isTeamcity) {
    progressScopes.pop()
    tsm.blockClosed({ name: message })
  } else if (isEnabledFor(Level.DETAIL)) {
    console.log(progressStyle(`...${message} done`))
  }
}

export function progressScope(message: string, callable: () => void) {
  progressStart(message)
  try {
    callable()
  } finally {
    progressFinish(message)
  }
}

export async function progressScopeAsync(
  message: string,
  callable: () => Promise<void>,
) {
  progressStart(message)
  try {
    await callable()
  } finally {
    progressFinish(message)
  }
}

// Resolves `--quiet`/`--no-quiet`, defaulting to quiet under an AI agent, as
// siso does. Under an agent, the command's result is also said on exit, as
// the little output left could otherwise be taken for a failure.
export function setQuiet(
  requested: boolean | undefined,
  commandName: string,
  env: NodeJS.ProcessEnv = process.env,
) {
  const agentEnvVars = requested === undefined ? activeAiAgentEnvVars(env) : []
  const quiet = requested ?? agentEnvVars.length > 0
  level = quiet ? Level.INFO : Level.DETAIL
  if (!agentEnvVars.length) {
    return
  }
  status(
    `Detected AI agent env (${agentEnvVars.join(', ')}). Defaulting to `
      + '--quiet to reduce context pollution. User-supplied --verbose or '
      + '--no-quiet take precedence.',
    true,
  )
  process.on('exit', (code) => {
    console.log(
      code === 0
        ? `The ${commandName} command has finished successfully.`
        : `The ${commandName} command has finished with an error.`,
    )
  })
}

export function log(messageLevel: Level, message: string) {
  if (isEnabledFor(messageLevel)) {
    console.log(message)
  }
}

// A line only worth it to a person following along, such as one per file
// handled.
export function detail(message: string) {
  log(Level.DETAIL, message)
}

export function status(message: string, alreadyStyled: boolean = false) {
  if (!isEnabledFor(Level.INFO)) {
    return
  }
  if (isTeamcity) {
    tsm.progressMessage(message)
  } else {
    console.log(alreadyStyled ? message : statusStyle(message))
  }
}

export function error(message: string) {
  if (!isEnabledFor(Level.ERROR)) {
    return
  }
  if (isTeamcity) {
    tsm.message({ text: message, status: 'ERROR' })
  } else {
    console.error(errorStyle(message))
  }
}

export function warn(message: string) {
  if (!isEnabledFor(Level.WARNING)) {
    return
  }
  if (isTeamcity) {
    tsm.message({ text: message, status: 'WARNING' })
  } else {
    console.error(warningStyle(message))
  }
}

export function updateStatus(
  projectUpdateStatus: { name: string; ref: string; phase: string }[],
) {
  const statusLines = Object.values(projectUpdateStatus).map(
    (entry) =>
      `${styleText('bold', entry.name)} (${entry.ref}): ${statusStyle(
        entry.phase,
      )}`,
  )
  logUpdate(statusLines.join(os.EOL))
}

export function command(dir: string | undefined, cmd: string, args: string[]) {
  if (!isEnabledFor(Level.DETAIL)) {
    return
  }
  console.log(divider)
  if (dir) {
    console.log(cmdDirStyle(dir))
  }
  status(`${cmdArrowStyle('>')} ${cmdCmdStyle(cmd)} ${args.join(' ')}`, true)
}
