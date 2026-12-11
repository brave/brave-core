// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/android/pdf_text_extractor_android.h"

#include <utility>

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "base/check.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "brave/browser/ai_chat/android/jni_headers/PdfTextExtractorBridge_jni.h"

namespace ai_chat {

namespace {

constexpr base::TimeDelta kExtractionTimeout = base::Seconds(30);

}  // namespace

// static
bool PdfTextExtractorAndroid::IsSupported() {
  return Java_PdfTextExtractorBridge_isSupported(
      base::android::AttachCurrentThread());
}

PdfTextExtractorAndroid::PdfTextExtractorAndroid() = default;

PdfTextExtractorAndroid::~PdfTextExtractorAndroid() {
  Cleanup();
}

void PdfTextExtractorAndroid::ExtractText(
    content::BrowserContext* browser_context,
    std::vector<uint8_t> file_bytes,
    const base::FilePath::StringType& extension,
    ExtractTextCallback callback) {
  CHECK(!callback_) << "ExtractText called while extraction in progress";
  callback_ = std::move(callback);

  if (!IsSupported()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&PdfTextExtractorAndroid::Finish,
                       weak_ptr_factory_.GetWeakPtr(), std::nullopt));
    return;
  }

  timeout_timer_.Start(FROM_HERE, kExtractionTimeout,
                       base::BindOnce(&PdfTextExtractorAndroid::Finish,
                                      base::Unretained(this), std::nullopt));
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&WriteBytesToTempFile, std::move(file_bytes), extension),
      base::BindOnce(&PdfTextExtractorAndroid::OnTempFileWritten,
                     weak_ptr_factory_.GetWeakPtr()));
}

void PdfTextExtractorAndroid::OnTextExtracted(JNIEnv* env,
                                              std::optional<std::string> text) {
  // The Java bridge is done and has dropped its pointer to us.
  java_bridge_.Reset();
  Finish(std::move(text));
}

void PdfTextExtractorAndroid::OnTempFileWritten(
    std::optional<base::FilePath> temp_path) {
  if (!temp_path) {
    Finish(std::nullopt);
    return;
  }
  temp_file_path_ = *temp_path;

  JNIEnv* env = base::android::AttachCurrentThread();
  java_bridge_ =
      Java_PdfTextExtractorBridge_create(env, reinterpret_cast<intptr_t>(this));
  Java_PdfTextExtractorBridge_extract(env, java_bridge_,
                                      temp_file_path_.value());
}

void PdfTextExtractorAndroid::Finish(std::optional<std::string> result) {
  timeout_timer_.Stop();
  Cleanup();
  if (callback_) {
    // May delete |this|.
    std::move(callback_).Run(std::move(result));
  }
}

void PdfTextExtractorAndroid::Cleanup() {
  weak_ptr_factory_.InvalidateWeakPtrs();
  if (java_bridge_) {
    // Cancels the extraction; Java will not call back after this.
    Java_PdfTextExtractorBridge_destroy(base::android::AttachCurrentThread(),
                                        java_bridge_);
    java_bridge_.Reset();
  }
  if (!temp_file_path_.empty()) {
    // The file is a copy of the user's upload, so delete it even at shutdown.
    base::ThreadPool::PostTask(
        FROM_HERE,
        {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
         base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
        base::GetDeleteFileCallback(temp_file_path_));
    temp_file_path_.clear();
  }
}

}  // namespace ai_chat

DEFINE_JNI(PdfTextExtractorBridge)
