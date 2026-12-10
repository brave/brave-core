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

// Extracts text from a PDF using the platform PDF renderer, which androidx.pdf
// runs in an isolated (sandboxed) process. See PdfTextExtractorBridge.java.
// Yields std::nullopt when the OS does not support PDF text extraction.
class PdfTextExtractorAndroid : public FileTextExtractor {
 public:
  PdfTextExtractorAndroid();
  ~PdfTextExtractorAndroid() override;

  PdfTextExtractorAndroid(const PdfTextExtractorAndroid&) = delete;
  PdfTextExtractorAndroid& operator=(const PdfTextExtractorAndroid&) = delete;

  // Whether the OS can extract PDF text. When it cannot, ExtractText() always
  // yields std::nullopt.
  static bool IsSupported();

  // FileTextExtractor:
  void ExtractText(content::BrowserContext* browser_context,
                   std::vector<uint8_t> file_bytes,
                   const base::FilePath::StringType& extension,
                   ExtractTextCallback callback) override;

  // Called from Java with the extracted text, or std::nullopt on failure.
  void OnTextExtracted(JNIEnv* env, std::optional<std::string> text);

 private:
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
