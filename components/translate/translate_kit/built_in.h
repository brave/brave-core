// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_TRANSLATE_TRANSLATE_KIT_BUILT_IN_H_
#define BRAVE_COMPONENTS_TRANSLATE_TRANSLATE_KIT_BUILT_IN_H_

#include <string_view>

#include "base/files/file_path.h"
#include "base/scoped_native_library.h"
#include "brave/components/translate/translate_kit/built_in_path.h"

namespace brave_translate {

// Returns the function of the built-in engine that has the TranslateKit ABI
// name `name` (see translate_kit_structs.h), or nullptr.
void* GetBuiltInFunction(std::string_view name);

// Stands in for base::ScopedNativeLibrary in TranslateKitClient. Without a
// library path, or with the built-in path, it loads no file, and the functions
// are the ones of the built-in engine.
class TranslateKitLibrary {
 public:
  explicit TranslateKitLibrary(const base::FilePath& library_path)
      : built_in_(library_path.empty() || IsBuiltInLibraryPath(library_path)),
        library_(built_in_ ? base::ScopedNativeLibrary()
                           : base::ScopedNativeLibrary(library_path)) {}

  bool is_valid() const { return built_in_ || library_.is_valid(); }

  void* GetFunctionPointer(const char* function_name) const {
    return built_in_ ? GetBuiltInFunction(function_name)
                     : library_.GetFunctionPointer(function_name);
  }

  const base::NativeLibraryLoadError* GetError() const {
    return library_.GetError();
  }

 private:
  const bool built_in_;
  base::ScopedNativeLibrary library_;
};

}  // namespace brave_translate

#endif  // BRAVE_COMPONENTS_TRANSLATE_TRANSLATE_KIT_BUILT_IN_H_
