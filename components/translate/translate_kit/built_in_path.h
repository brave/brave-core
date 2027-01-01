// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_TRANSLATE_TRANSLATE_KIT_BUILT_IN_PATH_H_
#define BRAVE_COMPONENTS_TRANSLATE_TRANSLATE_KIT_BUILT_IN_PATH_H_

#include <vector>

#include "base/files/file_path.h"

namespace brave_translate {

// The library path that stands for the engine linked into the browser
// (brave_translate_kit.cc), in place of a library file.
inline constexpr base::FilePath::CharType kBuiltInLibraryPath[] =
    FILE_PATH_LITERAL("brave:built-in");

inline bool IsBuiltInLibraryPath(const base::FilePath& path) {
  return path.value() == kBuiltInLibraryPath;
}

// The libraries the service process preloads on Windows: a file, if any.
inline std::vector<base::FilePath> GetLibrariesToPreload(
    const base::FilePath& library_path) {
  if (IsBuiltInLibraryPath(library_path)) {
    return {};
  }
  return {library_path};
}

}  // namespace brave_translate

#endif  // BRAVE_COMPONENTS_TRANSLATE_TRANSLATE_KIT_BUILT_IN_PATH_H_
