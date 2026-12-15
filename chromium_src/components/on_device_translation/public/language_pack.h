/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_CHROMIUM_SRC_COMPONENTS_ON_DEVICE_TRANSLATION_PUBLIC_LANGUAGE_PACK_H_
#define BRAVE_CHROMIUM_SRC_COMPONENTS_ON_DEVICE_TRANSLATION_PUBLIC_LANGUAGE_PACK_H_

// Keep upstream's en-es and en-ru configs and the full pack map under these
// names. Quote includes see the placeholders and the two published packs.
#define kTranslateKitEnEsConfig kTranslateKitEnEsConfig_ChromiumImpl
#define kTranslateKitEnRuConfig kTranslateKitEnRuConfig_ChromiumImpl
#define kLanguagePackComponentConfigMap \
  kLanguagePackComponentConfigMap_ChromiumImpl

#include <components/on_device_translation/public/language_pack.h>  // IWYU pragma: export

#undef kTranslateKitEnEsConfig
#undef kTranslateKitEnRuConfig
#undef kLanguagePackComponentConfigMap

namespace on_device_translation {

// Placeholder. Not a real component key.
inline constexpr LanguagePackComponentConfig kTranslateKitEnEsConfig = {
    .language1 = SupportedLanguage::kEn,
    .language2 = SupportedLanguage::kEs,
    .public_key_sha = {0xb7, 0xe5, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06,
                       0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e,
                       0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16,
                       0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e},
};

// Placeholder. Not a real component key.
inline constexpr LanguagePackComponentConfig kTranslateKitEnRuConfig = {
    .language1 = SupportedLanguage::kEn,
    .language2 = SupportedLanguage::kRu,
    .public_key_sha = {0xb7, 0x72, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06,
                       0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e,
                       0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16,
                       0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e},
};

// Packs Brave publishes. A LanguagePackKey with no entry here is not offered.
inline constexpr auto kLanguagePackComponentConfigMap =
    base::MakeFixedFlatMap<LanguagePackKey, const LanguagePackComponentConfig*>(
        {{LanguagePackKey::kEn_Es, &kTranslateKitEnEsConfig},
         {LanguagePackKey::kEn_Ru, &kTranslateKitEnRuConfig}});

}  // namespace on_device_translation

#endif  // BRAVE_CHROMIUM_SRC_COMPONENTS_ON_DEVICE_TRANSLATION_PUBLIC_LANGUAGE_PACK_H_
