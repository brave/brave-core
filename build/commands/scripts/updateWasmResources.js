/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import config from '../lib/config.ts'
import path from 'node:path'
import util from '../lib/util.ts'
import { program } from '../lib/program.ts'

program
  .description(
    'Update the wasm resources in brave/third_party/{wasm,zcash_wasm}',
  )
  .action(() => {
    const thirdParty = path.join(config.srcDir, 'brave', 'third_party')
    const script = path.join(thirdParty, 'wasm', 'update.py')
    for (const workspace of ['wasm', 'zcash_wasm']) {
      util.run(
        'vpython3',
        [script, path.join(thirdParty, workspace)],
        config.defaultOptions,
      )
    }
  })
  .parse()
