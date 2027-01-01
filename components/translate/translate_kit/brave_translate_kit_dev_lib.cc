// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Development only: exports the built-in engine as a TranslateKit library.

#include <cstdlib>

#include "base/files/file_path.h"
#include "base/files/memory_mapped_file.h"
#include "components/on_device_translation/service/translate_kit_structs.h"
#include "third_party/icu/source/common/unicode/udata.h"

namespace {

// This library has its own copy of ICU, which the host cannot load the data
// into. The data file (icudtl.dat) is the path in TRANSLATE_KIT_ICU_DATA.
[[maybe_unused]] const bool g_icu_data_loaded = [] {
  const char* path = std::getenv("TRANSLATE_KIT_ICU_DATA");
  if (!path) {
    return false;
  }
  auto* file = new base::MemoryMappedFile();
  UErrorCode status = U_ZERO_ERROR;
  if (!file->Initialize(base::FilePath(path))) {
    return false;
  }
  udata_setCommonData(file->data(), &status);
  return U_SUCCESS(status) != 0;
}();

}  // namespace

#define EXPORT __attribute__((visibility("default")))
#define EXPORT_FUNCTION(ret, name, params, args) \
  namespace brave_translate {                    \
  ret name params;                               \
  }                                              \
  extern "C" EXPORT ret name params {            \
    return brave_translate::name args;           \
  }

EXPORT_FUNCTION(bool, GetTranslateKitVersion, (TranslateKitVersion * v), (v))
EXPORT_FUNCTION(void,
                InitializeStorageBackend,
                (FileExistsFn a,
                 OpenForReadOnlyMemoryMapFn b,
                 DeleteReadOnlyMemoryRegionFn c,
                 ReadOnlyMemoryRegionDataFn d,
                 ReadOnlyMemoryRegionLengthFn e,
                 std::uintptr_t f),
                (a, b, c, d, e, f))
EXPORT_FUNCTION(std::uintptr_t, CreateTranslateKit, (), ())
EXPORT_FUNCTION(void, DeleteTranslateKit, (std::uintptr_t k), (k))
EXPORT_FUNCTION(bool,
                TranslateKitSetLanguagePackages,
                (std::uintptr_t k, TranslateKitSetLanguagePackagesArgs a),
                (k, a))
EXPORT_FUNCTION(std::uintptr_t,
                TranslateKitCreateTranslator,
                (std::uintptr_t k,
                 TranslateKitLanguage s,
                 TranslateKitLanguage t),
                (k, s, t))
EXPORT_FUNCTION(void, DeleteTranslator, (std::uintptr_t t), (t))
EXPORT_FUNCTION(bool,
                TranslatorTranslate,
                (std::uintptr_t t,
                 TranslateKitInputText i,
                 void (*c)(TranslateKitOutputText, std::uintptr_t),
                 std::uintptr_t u),
                (t, i, c, u))
