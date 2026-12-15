/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/color/chrome_color_mixers.h"

#include "build/build_config.h"
#include "chrome/browser/ui/color/material_chrome_color_mixer.h"

namespace {

// There are some new color mixers that we don't need to call here.
// Replace them with this empty color.
// As call order of color mixer is important, we call some of them
// from where we want to. Just changing order could overwrite previous
// colors.
void EmptyColorMixer(ui::ColorProvider* provider,
                     const ui::ColorProviderKey& key) {}

// On desktop AddMaterialChromeColorMixer() runs from
// AddBravifiedChromeThemeColorMixer() instead; Android doesn't use that path.
void MaybeAddMaterialChromeColorMixer(ui::ColorProvider* provider,
                                      const ui::ColorProviderKey& key) {
#if BUILDFLAG(IS_ANDROID)
  AddMaterialChromeColorMixer(provider, key);
#endif
}

}  // namespace

#include <chrome/browser/ui/color/chrome_color_mixers.cc>
