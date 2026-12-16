/* Copyright (c) 2018 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

/**
 * This file manages the following:
 * - Lists of files needed to be translated (Which is all top level GRD and JSON files)
 * - All mappings for auto-generated Brave files from the associated Chromium files.
 * - Top level global string replacements, such as replacing Chromium with Brave
 */

import path from 'node:path'
import fs from 'node:fs'
import { styleText } from 'node:util'
import { JSDOM } from 'jsdom'
import rootDir from './rootDir.ts'

// Change to `true` for verbose console log output of GRD traversal
const verboseLogFindGrd = false
const srcDir = path.join(rootDir, 'src')

// chromium_strings.grd and any of its parts files that we track localization
// for in l10n service.
// These map to brave/app/resources/chromium_strings*.xtb
const chromiumStringsPath = path.resolve(
  path.join(srcDir, 'chrome', 'app', 'chromium_strings.grd'),
)
const braveStringsPath = path.resolve(
  path.join(srcDir, 'brave', 'app', 'brave_strings.grd'),
)
const chromiumSettingsPartPath = path.resolve(
  path.join(srcDir, 'chrome', 'app', 'settings_chromium_strings.grdp'),
)
const braveSettingsPartPath = path.resolve(
  path.join(srcDir, 'brave', 'app', 'settings_brave_strings.grdp'),
)

// Replace android strings.
const androidUiStringsPath = path.join(
  srcDir,
  'ui',
  'android',
  'java',
  'strings',
  'android_ui_strings.grd',
)
const braveAndroidUiStringsPath = path.join(
  srcDir,
  'brave',
  'ui',
  'android',
  'java',
  'strings',
  'android_ui_strings.grd',
)
const androidChromeStringsPath = path.resolve(
  path.join(
    srcDir,
    'chrome',
    'browser',
    'ui',
    'android',
    'strings',
    'android_chrome_strings.grd',
  ),
)
const braveAndroidChromeStringsPath = path.resolve(
  path.join(
    srcDir,
    'brave',
    'browser',
    'ui',
    'android',
    'strings',
    'android_chrome_strings.grd',
  ),
)
const androidTabUiStringsPath = path.resolve(
  path.join(
    srcDir,
    'chrome',
    'android',
    'features',
    'tab_ui',
    'java',
    'strings',
    'android_chrome_tab_ui_strings.grd',
  ),
)
const braveAndroidTabUiStringsPath = path.resolve(
  path.join(
    srcDir,
    'brave',
    'android',
    'features',
    'tab_ui',
    'java',
    'strings',
    'android_chrome_tab_ui_strings.grd',
  ),
)
const androidWebappsStringsPath = path.resolve(
  path.join(
    srcDir,
    'components',
    'webapps',
    'browser',
    'android',
    'android_webapps_strings.grd',
  ),
)
const braveAndroidWebappsStringsPath = path.resolve(
  path.join(
    srcDir,
    'brave',
    'components',
    'webapps',
    'browser',
    'android',
    'android_webapps_strings.grd',
  ),
)
const androidBrowserUiStringsPath = path.resolve(
  path.join(
    srcDir,
    'components',
    'browser_ui',
    'strings',
    'android',
    'browser_ui_strings.grd',
  ),
)
const braveAndroidBrowserUiStringsPath = path.resolve(
  path.join(
    srcDir,
    'brave',
    'components',
    'browser_ui',
    'strings',
    'android',
    'browser_ui_strings.grd',
  ),
)

// component_chromium_strings.grd and any of its parts files that we track
// localization for in l10n service.
// These map to brave/app/strings/components_chromium_strings*.xtb
const chromiumComponentsChromiumStringsPath = path.resolve(
  path.join(srcDir, 'components', 'components_chromium_strings.grd'),
)
const braveComponentsBraveStringsPath = path.resolve(
  path.join(srcDir, 'brave', 'components', 'components_brave_strings.grd'),
)

// components/component_strings.grd and any of its parts files that we track
// localization for in l10n service.
// These map to brave/components/component_strings*.xtb
const chromiumComponentsStringsPath = path.resolve(
  path.join(srcDir, 'components', 'components_strings.grd'),
)
const braveComponentsStringsPath = path.resolve(
  path.join(srcDir, 'brave', 'components', 'components_strings.grd'),
)
const chromiumPrivacySandboxStringsPath = path.join(
  srcDir,
  'components',
  'privacy_sandbox_strings.grd',
)
const bravePrivacySandboxStringsPath = path.join(
  srcDir,
  'brave',
  'components',
  'privacy_sandbox_strings.grd',
)
const chromiumExtensionsStringsPath = path.join(
  srcDir,
  'extensions',
  'strings',
  'extensions_strings.grd',
)
const braveExtensionsStringsPath = path.join(
  srcDir,
  'brave',
  'extensions',
  'strings',
  'extensions_strings.grd',
)

const chromiumPermissionsAndroidStringsPath = path.join(
  srcDir,
  'components',
  'permissions',
  'android',
  'permissions_android_strings.grd',
)
const bravePermissionsAndroidStringsPath = path.join(
  srcDir,
  'brave',
  'components',
  'permissions',
  'android',
  'permissions_android_strings.grd',
)

const chromiumKeyboardAccessoryStringsPath = path.join(
  srcDir,
  'chrome',
  'browser',
  'keyboard_accessory',
  'android',
  'internal',
  'java',
  'strings',
  'android_keyboard_accessory_strings.grd',
)
const braveKeyboardAccessoryStringsPath = path.join(
  srcDir,
  'brave',
  'browser',
  'keyboard_accessory',
  'android',
  'internal',
  'java',
  'strings',
  'android_keyboard_accessory_strings.grd',
)

// generated_resources.grd and any of its parts files that we track localization
// for in l10n service. There is also chromeos_strings.grdp, but we don't need
// to track it here because it is explicitly skipped in l10n service python
// scripts.
// These map to brave/app/resources/generated_resoruces*.xtb
const chromiumGeneratedResourcesPath = path.resolve(
  path.join(srcDir, 'chrome', 'app', 'generated_resources.grd'),
)
const braveGeneratedResourcesPath = path.resolve(
  path.join(srcDir, 'brave', 'app', 'generated_resources.grd'),
)
const chromiumGeneratedResourcesExcludes = new Set(['chromeos_strings.grdp'])

// locale_settings_*.grd don't have any strings that we currently want to
// override, but they are missing <output .../> and <file .../> tags for some
// languages that we want to support (such as 'si'). Adding them here would let
// us use chromium-rebase-l10n.py script to insert the missing tags and will
// allow to use l10n service to translate for the missing languages.
const chromiumLocaleSettingsLinux = path.resolve(
  path.join(srcDir, 'chrome', 'app', 'resources', 'locale_settings_linux.grd'),
)
const braveLocaleSettingsLinux = path.resolve(
  path.join(srcDir, 'brave', 'app', 'resources', 'locale_settings_linux.grd'),
)
const chromiumLocaleSettingsMac = path.resolve(
  path.join(srcDir, 'chrome', 'app', 'resources', 'locale_settings_mac.grd'),
)
const braveLocaleSettingsMac = path.resolve(
  path.join(srcDir, 'brave', 'app', 'resources', 'locale_settings_mac.grd'),
)
const chromiumLocaleSettingsWin = path.resolve(
  path.join(srcDir, 'chrome', 'app', 'resources', 'locale_settings_win.grd'),
)
const braveLocaleSettingsWin = path.resolve(
  path.join(srcDir, 'brave', 'app', 'resources', 'locale_settings_win.grd'),
)

// The following are not generated files but still need to be tracked so they
// get sent to l10n service. These xtb files don't need to be copied anywhere.
// brave_generated_resources.grd maps to
//     brave/app/resources/brave_generated_resources*.xtb,
// brave_components_strings.grd maps to
//     brave/components/resources/strings/brave_components_resources*.xtb
// messages.json localization is handled inside of brave extension.
const braveSpecificGeneratedResourcesPath = path.resolve(
  path.join(srcDir, 'brave', 'app', 'brave_generated_resources.grd'),
)
const braveResourcesComponentsStringsPath = path.resolve(
  path.join(
    srcDir,
    'brave',
    'components',
    'resources',
    'brave_components_strings.grd',
  ),
)
const braveExtensionMessagesPath = path.resolve(
  path.join(
    srcDir,
    'brave',
    'components',
    'brave_extension',
    'extension',
    'brave_extension',
    '_locales',
    'en_US',
    'messages.json',
  ),
)
const braveAndroidBraveStringsPath = path.resolve(
  path.join(
    srcDir,
    'brave',
    'browser',
    'ui',
    'android',
    'strings',
    'android_brave_strings.grd',
  ),
)
const braveAndroidQuickSearchEnginesStringsPath = path.resolve(
  path.join(
    srcDir,
    'brave',
    'browser',
    'quick_search_engines',
    'android',
    'java',
    'strings',
    'android_quick_search_engines_strings.grd',
  ),
)

// Chromium file path -> the Brave file path it is copied to.
type Mapping = Record<string, string>

// Brave GRD(P) path -> the parts it has that Chromium's no longer has.
type RemovedParts = Map<string, Set<string>>

// Cache for pre-computed values.
const _memoizeCache = new Map<object, unknown>()

// Lazily computes and caches a value, keyed by the caller's function reference.
function memoize<T>(fn: object, compute: () => T): T {
  if (!_memoizeCache.has(fn)) {
    _memoizeCache.set(fn, compute())
  }
  return _memoizeCache.get(fn) as T
}

// Helper function to find all grdp parts in a grd.
function getGrdPartsFromGrd(grdPath: string): string[] {
  const grd = new JSDOM(fs.readFileSync(grdPath, 'utf8'))
  const partTags = grd.window.document.getElementsByTagName('part')
  const parts: string[] = []
  for (const partTag of partTags) {
    const file = partTag.getAttribute('file')
    if (file !== null) {
      parts.push(file)
    }
  }
  return parts
}

// Helper function to create a mapping for grd and all of its grdp parts.
function addGrd(
  chromiumPath: string,
  bravePath: string,
  exclude: Set<string> = new Set(),
): Mapping {
  if (verboseLogFindGrd) {
    console.log('Adding mappings for GRD: ' + chromiumPath)
  }
  if (!fs.existsSync(chromiumPath)) {
    const err = new Error(
      `addGrd: Error. File not found at path "${chromiumPath}"`,
    )
    console.error(err)
    throw err
  }
  let mapping: Mapping = {}
  // Add grd parts before grd because chromium-rebase-l10n.py expects them to be
  // processed first.
  const grdps = getGrdPartsFromGrd(chromiumPath)
  if (grdps.length) {
    const chromiumDir = path.dirname(chromiumPath)
    const braveDir = path.dirname(bravePath)
    for (const grdp of grdps) {
      if (exclude.has(grdp)) {
        continue
      }
      const chromiumGrdpPath = path.resolve(path.join(chromiumDir, grdp))
      const braveGrdpPath = path.resolve(path.join(braveDir, grdp))
      // grdp files can have their own grdp parts too
      mapping = {
        ...mapping,
        ...addGrd(chromiumGrdpPath, braveGrdpPath, exclude),
      }
    }
    if (verboseLogFindGrd) {
      console.log('  - Added ' + (Object.keys(mapping).length - 1) + ' GRDP.')
    }
  }
  mapping[chromiumPath] = bravePath
  return mapping
}

// Helper functions that's, for a given pair of chromium to brave GRD mapping
// from the supplied map, determines which GRDP parts are no longer present in
// the chromium GRD or GRDP file.
function getRemovedGRDParts(mapping: Mapping): RemovedParts {
  const removedMap: RemovedParts = new Map()
  for (const [sourcePath, destPath] of Object.entries(mapping)) {
    // A GRDP new upstream has no Brave copy yet.
    if (
      ['.grd', '.grdp'].includes(path.extname(destPath))
      && fs.existsSync(destPath)
    ) {
      const braveGRDPs = getGrdPartsFromGrd(destPath)
      const chromiumGRDPs = getGrdPartsFromGrd(sourcePath)
      const removed = new Set<string>()
      for (const braveGRDP of braveGRDPs) {
        if (!chromiumGRDPs.includes(braveGRDP)) {
          removed.add(braveGRDP)
        }
      }
      if (removed.size) {
        removedMap.set(destPath, removed)
      }
    }
  }
  return removedMap
}

// Deletes the Brave copies of the GRDP parts in `removedMap`, and of their own
// parts, except for any that `mapping` still copies to, and returns the paths
// deleted.
function deleteRemovedGRDParts(
  removedMap: RemovedParts,
  mapping: Mapping,
): string[] {
  const mapped = new Set(Object.values(mapping))
  const deleted: string[] = []
  const deletePart = (partPath: string): void => {
    if (mapped.has(partPath) || !fs.existsSync(partPath)) {
      return
    }
    for (const part of getGrdPartsFromGrd(partPath)) {
      deletePart(path.resolve(path.dirname(partPath), part))
    }
    fs.unlinkSync(partPath)
    deleted.push(partPath)
  }
  for (const [grdPath, parts] of removedMap.entries()) {
    for (const part of parts) {
      deletePart(path.resolve(path.dirname(grdPath), part))
    }
  }
  return deleted
}

// Add all GRD mappings here.
function getAutoGeneratedGrdMappings(): Mapping {
  return memoize(getAutoGeneratedGrdMappings, () => {
    console.log(
      styleText('italic', 'Recursing through GRD to find GRDP files...'),
    )
    // Brave specific only grd and grdp files should NOT be added.
    // Using AddGrd will add GRD and all of its GRDPs.
    const result = {
      ...addGrd(chromiumComponentsStringsPath, braveComponentsStringsPath),
      ...addGrd(chromiumExtensionsStringsPath, braveExtensionsStringsPath),
      ...addGrd(
        chromiumPrivacySandboxStringsPath,
        bravePrivacySandboxStringsPath,
      ),
      ...addGrd(
        chromiumGeneratedResourcesPath,
        braveGeneratedResourcesPath,
        chromiumGeneratedResourcesExcludes,
      ),
      ...addGrd(chromiumLocaleSettingsLinux, braveLocaleSettingsLinux),
      ...addGrd(chromiumLocaleSettingsMac, braveLocaleSettingsMac),
      ...addGrd(chromiumLocaleSettingsWin, braveLocaleSettingsWin),
      ...addGrd(androidChromeStringsPath, braveAndroidChromeStringsPath),
      ...addGrd(androidUiStringsPath, braveAndroidUiStringsPath),
      ...addGrd(androidTabUiStringsPath, braveAndroidTabUiStringsPath),
      ...addGrd(androidWebappsStringsPath, braveAndroidWebappsStringsPath),
      ...addGrd(androidBrowserUiStringsPath, braveAndroidBrowserUiStringsPath),
      ...addGrd(
        chromiumPermissionsAndroidStringsPath,
        bravePermissionsAndroidStringsPath,
      ),
      ...addGrd(
        chromiumKeyboardAccessoryStringsPath,
        braveKeyboardAccessoryStringsPath,
      ),
    }
    console.log(
      styleText('italic', 'Done recursing through GRD to find GRDP files.'),
    )
    return result
  })
}

function getChromiumToAutoGeneratedBraveMapping(): Mapping {
  return memoize(getChromiumToAutoGeneratedBraveMapping, () => {
    // When adding new grd or grdp files, never add a grdp part path without a
    // parent grd path, but add the grd parts to the mapping before the parent
    // grd, becase chromium-rebase-l10n.py expects them to be processed first.
    // Group them with a leading and trailing newline to keep this file
    // organized. The first 3 are added explicitly because we change the file
    // names.
    return {
      [chromiumSettingsPartPath]: braveSettingsPartPath,
      [chromiumStringsPath]: braveStringsPath,

      [chromiumComponentsChromiumStringsPath]: braveComponentsBraveStringsPath,

      ...getAutoGeneratedGrdMappings(),
    }
  })
}

const l10nUtil = {
  // Same as with chromiumToAutoGeneratedBraveMapping but maps in the opposite direction
  getAutoGeneratedBraveToChromiumMapping: (): Mapping => {
    return memoize(l10nUtil.getAutoGeneratedBraveToChromiumMapping, () =>
      Object.fromEntries(
        Object.entries(getChromiumToAutoGeneratedBraveMapping()).map(
          ([chromiumPath, bravePath]) => [bravePath, chromiumPath],
        ),
      ),
    )
  },

  // All paths which are generated
  getBraveAutoGeneratedPaths: (): string[] => {
    return Object.values(getChromiumToAutoGeneratedBraveMapping())
  },

  // All paths which are not generated
  getBraveNonGeneratedPaths: (): string[] => {
    return memoize(l10nUtil.getBraveNonGeneratedPaths, () => {
      return [
        braveSpecificGeneratedResourcesPath,
        braveResourcesComponentsStringsPath,
        braveExtensionMessagesPath,
        braveAndroidBraveStringsPath,
        braveAndroidQuickSearchEnginesStringsPath,
      ]
    })
  },

  // Brave specific strings and Chromium mapped Brave strings will be here.
  // But you only need to add the Brave specific strings manually here.
  getAllBravePaths: (): string[] => {
    return l10nUtil
      .getBraveNonGeneratedPaths()
      .concat(l10nUtil.getBraveAutoGeneratedPaths())
  },

  // Get all GRD and JSON paths whether they are generated or not
  // Push and pull scripts for l10n use this.
  // Crowdin manages files per grd and not per grd or grdp.
  // This is because only 1 xtb is created per grd per locale even if it has multiple grdp files.
  getBraveTopLevelPaths: (): string[] => {
    return l10nUtil
      .getAllBravePaths()
      .filter((x) => ['grd', 'json'].includes(x.split('.').pop() ?? ''))
  },

  getRemovedGRDParts,
  deleteRemovedGRDParts,

  // Helper function to pretty print removed GRDP file names.
  logRemovedGRDParts: (mapping: RemovedParts): void => {
    if (mapping.size) {
      console.log(
        '\n**************************************************************************',
      )
      console.log(
        'The following GRDP files are no longer in the corresponding Chromium GRDs, and their Brave copies were deleted:\n',
      )
      for (const [grd, grdps] of mapping.entries()) {
        console.log('  From ' + grd + ':')
        for (const grdp of grdps) {
          console.log('    - ' + grdp)
        }
      }
    }
  },

  // This simply copies the content of Chromium files to their mapped Brave
  // equivalents. Additionally, it deletes the Brave copies of GRDP files that
  // are no longer in the Chromium GRD files, before the copy, so that a part
  // moved to another file the mapping copies to is written again.
  rebaseBraveStringFilesOnChromiumL10nFiles:
    async (): Promise<RemovedParts> => {
      const removedMap = getRemovedGRDParts(getAutoGeneratedGrdMappings())
      deleteRemovedGRDParts(
        removedMap,
        getChromiumToAutoGeneratedBraveMapping(),
      )
      const ops = Object.entries(getChromiumToAutoGeneratedBraveMapping()).map(
        async ([sourcePath, destPath]) => {
          console.log(
            'Resetting '
              + path.relative(srcDir, destPath)
              + ' <- '
              + path.relative(srcDir, sourcePath),
          )
          return await fs.copyFile(sourcePath, destPath, (err) => {
            if (err) {
              console.log('Error: ' + err)
            }
          })
        },
      )
      await Promise.all(ops)
      return removedMap
    },
} // const l10nUtil

export default l10nUtil
