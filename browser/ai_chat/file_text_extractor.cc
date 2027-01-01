// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/file_text_extractor.h"

#include "base/files/file_util.h"
#include "brave/browser/ai_chat/file_text_extractor_base.h"

namespace ai_chat {

std::optional<base::FilePath> WriteBytesToTempFile(
    std::vector<uint8_t> file_bytes,
    base::FilePath::StringType extension) {
  const auto temp_dir = FileTextExtractorBase::GetTempFileDir();
  if (!temp_dir || !base::CreateDirectory(*temp_dir)) {
    return std::nullopt;
  }
  base::FilePath temp_path;
  if (!base::CreateTemporaryFileInDir(*temp_dir, &temp_path)) {
    return std::nullopt;
  }
  base::FilePath final_path = temp_path.AddExtension(extension);
  if (!base::Move(temp_path, final_path)) {
    base::DeleteFile(temp_path);
    return std::nullopt;
  }
  if (!base::WriteFile(final_path, file_bytes)) {
    base::DeleteFile(final_path);
    return std::nullopt;
  }
  return final_path;
}

}  // namespace ai_chat
