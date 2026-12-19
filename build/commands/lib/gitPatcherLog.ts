// Copyright (c) 2019 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { styleText } from 'node:util'
import * as Log from './log.ts'
import { patchApplyReasonMessages, getReasonName } from './gitPatcher.js'

type PatchStatus = {
  path: string
  patchPath: string
  reason: string
  error?: { message: string; stdout?: string; stderr?: string }
  warning?: string
}

export function printFailedPatchesInJsonFormat(
  allPatchStatus: PatchStatus[],
  bravePath: string,
) {
  const failedPatches = allPatchStatus.filter((patch) => patch.error)
  if (!failedPatches.length) {
    return
  }

  const patchFailuresOutput = failedPatches.map((patchStatus: PatchStatus) => {
    return {
      // Trimming the patch path to be relative to the brave core repo. We skip
      // the first character to avoid the trailing slash from the absolute
      // path.
      patchPath: patchStatus.patchPath.replace(bravePath, '').substring(1),
      reason: getReasonName(patchStatus.reason),
      path: patchStatus.path,
    }
  })

  console.log(
    styleText('red', `${failedPatches.length} Failed patches json breakdown:`),
  )
  console.log(JSON.stringify(patchFailuresOutput))
  console.log(Log.divider)
}

export function allPatchStatus(
  allPatchStatus: PatchStatus[],
  patchGroupName: string,
) {
  const successfulPatches = allPatchStatus.filter((p) => !p.error)
  const failedPatches = allPatchStatus.filter((p) => p.error)
  // The summary only matters once something failed.
  const summaryLevel = failedPatches.length ? Log.Level.INFO : Log.Level.DETAIL
  if (!allPatchStatus.length) {
    Log.log(
      summaryLevel,
      styleText(
        ['bold', 'italic'],
        `There were no ${patchGroupName} code patch updates to apply.`,
      ),
    )
    return
  }
  Log.log(
    summaryLevel,
    styleText(
      'bold',
      `There were ${allPatchStatus.length} ${patchGroupName} code patch updates to apply.`,
    ),
  )
  if (successfulPatches.length) {
    Log.log(
      summaryLevel,
      styleText('green', `${successfulPatches.length} successful patches:`),
    )
    successfulPatches.forEach((p) => logPatchStatus(p, Log.Level.DETAIL))
  }
  if (failedPatches.length) {
    console.log(styleText('red', `${failedPatches.length} failed patches:`))
    failedPatches.forEach((p) => logPatchStatus(p, Log.Level.INFO))
  }
}

function logPatchStatus(patchStatus: PatchStatus, level: Log.Level) {
  if (!Log.isEnabledFor(level)) {
    return
  }
  const success = !patchStatus.error
  const statusColor = success ? 'green' : 'red'
  console.log(
    styleText(
      [statusColor, 'bold', 'underline'],
      patchStatus.path || patchStatus.patchPath,
    ),
  )
  console.log(
    `  - Patch applied because: ${patchApplyReasonMessages[patchStatus.reason]}`,
  )
  if (patchStatus.error) {
    console.log(styleText('red', `  - Error - ${patchStatus.error.message}`))
  }
  if (patchStatus.warning) {
    console.warn(
      styleText('yellow', `  - Warning - ${patchStatus.warning}`, {
        stream: process.stderr,
      }),
    )
  }
  if (patchStatus.error) {
    if (patchStatus.error.stdout) {
      console.log(styleText('blue', patchStatus.error.stdout))
    }
    if (patchStatus.error.stderr) {
      console.error(
        styleText('red', patchStatus.error.stderr, { stream: process.stderr }),
      )
    }
  }
  console.log(Log.divider)
}
