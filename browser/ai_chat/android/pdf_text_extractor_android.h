// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_AI_CHAT_ANDROID_PDF_TEXT_EXTRACTOR_ANDROID_H_
#define BRAVE_BROWSER_AI_CHAT_ANDROID_PDF_TEXT_EXTRACTOR_ANDROID_H_

#include <optional>
#include <string>
#include <vector>

#include "base/android/scoped_java_ref.h"
#include "base/files/file_path.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "brave/browser/ai_chat/file_text_extractor.h"

namespace ai_chat {

// Extracts PDF text with androidx.pdf, which parses it in an isolated process.
class PdfTextExtractorAndroid : public FileTextExtractor {
 public:
  PdfTextExtractorAndroid();
  ~PdfTextExtractorAndroid() override;

  PdfTextExtractorAndroid(const PdfTextExtractorAndroid&) = delete;
  PdfTextExtractorAndroid& operator=(const PdfTextExtractorAndroid&) = delete;

  // When false, ExtractText() always yields std::nullopt.
  static bool IsSupported();

  // FileTextExtractor:
  void ExtractText(content::BrowserContext* browser_context,
                   std::vector<uint8_t> file_bytes,
                   const base::FilePath::StringType& extension,
                   ExtractTextCallback callback) override;

  // Called from Java.
  void OnTextExtracted(JNIEnv* env, std::optional<std::string> text);

 private:
  // Deletes the file if |extractor| is gone.
  static void OnTempFileWrittenOrDelete(
      base::WeakPtr<PdfTextExtractorAndroid> extractor,
      std::optional<base::FilePath> temp_path);
  void OnTempFileWritten(std::optional<base::FilePath> temp_path);
  void Finish(std::optional<std::string> result);
  void Cleanup();

  ExtractTextCallback callback_;
  base::FilePath temp_file_path_;
  base::android::ScopedJavaGlobalRef<jobject> java_bridge_;
  base::OneShotTimer timeout_timer_;
  base::WeakPtrFactory<PdfTextExtractorAndroid> weak_ptr_factory_{this};
};

}  // namespace ai_chat

#endif  // BRAVE_BROWSER_AI_CHAT_ANDROID_PDF_TEXT_EXTRACTOR_ANDROID_H_
