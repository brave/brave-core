// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_TRANSLATE_BUILT_IN_LIBRARY_SOURCE_H_
#define BRAVE_BROWSER_TRANSLATE_BUILT_IN_LIBRARY_SOURCE_H_

#include "base/files/file_path.h"
#include "chrome/browser/on_device_translation/library_source.h"

namespace on_device_translation {

// Provides the TranslateKit engine that is linked into the browser
// (//brave/components/translate/translate_kit): no library file, no install.
class BuiltInLibrarySource : public TranslateKitLibrarySource {
 public:
  BuiltInLibrarySource();
  ~BuiltInLibrarySource() override;

  // TranslateKitLibrarySource:
  bool IsSupported() const override;
  base::FilePath GetLibraryPath() const override;
  void Install() override;
};

}  // namespace on_device_translation

#endif  // BRAVE_BROWSER_TRANSLATE_BUILT_IN_LIBRARY_SOURCE_H_
