// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/translate/built_in_library_source.h"

#include "brave/components/translate/translate_kit/built_in_path.h"

namespace on_device_translation {

BuiltInLibrarySource::BuiltInLibrarySource() = default;
BuiltInLibrarySource::~BuiltInLibrarySource() = default;

bool BuiltInLibrarySource::IsSupported() const {
  return true;
}

base::FilePath BuiltInLibrarySource::GetLibraryPath() const {
  return base::FilePath(brave_translate::kBuiltInLibraryPath);
}

void BuiltInLibrarySource::Install() {
  // Always installed.
}

}  // namespace on_device_translation
