// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_AI_CHAT_FILE_TEXT_EXTRACTOR_H_
#define BRAVE_BROWSER_AI_CHAT_FILE_TEXT_EXTRACTOR_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"

namespace content {
class BrowserContext;
}  // namespace content

namespace ai_chat {

// Extracts text from an uploaded file. The extractor must be kept alive until
// the callback runs; destroying it earlier cancels the extraction.
class FileTextExtractor {
 public:
  using ExtractTextCallback =
      base::OnceCallback<void(std::optional<std::string>)>;

  virtual ~FileTextExtractor() = default;

  // |extension| is the file extension (without leading dot), used for MIME
  // type detection. Runs |callback| with std::nullopt on failure.
  virtual void ExtractText(content::BrowserContext* browser_context,
                           std::vector<uint8_t> file_bytes,
                           const base::FilePath::StringType& extension,
                           ExtractTextCallback callback) = 0;
};

// Writes |file_bytes| to a new temp file ending in |extension|. Blocking.
std::optional<base::FilePath> WriteBytesToTempFile(
    std::vector<uint8_t> file_bytes,
    base::FilePath::StringType extension);

}  // namespace ai_chat

#endif  // BRAVE_BROWSER_AI_CHAT_FILE_TEXT_EXTRACTOR_H_
