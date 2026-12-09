/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/speech/brave_speech_recognition_service.h"

#include <utility>

#include "base/command_line.h"
#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "brave/components/local_ai/core/features.h"
#include "brave/grit/brave_generated_resources.h"
#include "content/public/browser/service_process_host.h"

namespace speech {

namespace {

constexpr char kLitertThreadsSwitch[] = "brave-asr-litert-threads";

// One thread is the fastest: Chromium's pthreadpool runs each XNNPACK operator
// as a ThreadPool job, and for the 7-frame chunks that costs more than the
// extra threads give (int4 conformer: 39 ms at 1 thread, 47 ms at 4).
constexpr uint32_t kLitertDefaultThreads = 1;

// The process and its model stay this long after the last context closes.
constexpr base::TimeDelta kIdleTimeout = base::Seconds(60);

uint32_t GetLitertThreads() {
  unsigned threads = 0;
  if (base::StringToUint(
          base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
              kLitertThreadsSwitch),
          &threads) &&
      threads > 0) {
    return threads;
  }
  return kLitertDefaultThreads;
}

// Runs on a ThreadPool sequence that may block. Opens the files only: the
// utility process maps them.
local_ai::mojom::LitertAsrModelFilesPtr OpenLitertFiles(
    const base::FilePath& dir) {
  auto open = [&dir](const char* name, base::File& out) {
    out = base::File(dir.AppendASCII(name),
                     base::File::FLAG_OPEN | base::File::FLAG_READ);
    if (!out.IsValid()) {
      LOG(ERROR) << "LitertSpeechRecognition: cannot open "
                 << dir.AppendASCII(name);
      return false;
    }
    return true;
  };
  auto files = local_ai::mojom::LitertAsrModelFiles::New();
  if (!open("mel.tflite", files->mel) || !open("pre.tflite", files->pre) ||
      !open("conformer.tflite", files->conformer) ||
      !open("decoder.tflite", files->decoder) ||
      !open("tokens.txt", files->tokens)) {
    return nullptr;
  }
  // Only the multilingual model has prompts.
  base::File prompts(dir.AppendASCII("prompts.json"),
                     base::File::FLAG_OPEN | base::File::FLAG_READ);
  if (prompts.IsValid()) {
    files->prompts = std::move(prompts);
  }
  return files;
}

}  // namespace

// -----------------------------------------------
// LitertSpeechRecognitionLauncher

// static
LitertSpeechRecognitionLauncher* LitertSpeechRecognitionLauncher::Get() {
  static base::NoDestructor<LitertSpeechRecognitionLauncher> instance;
  return instance.get();
}

LitertSpeechRecognitionLauncher::LitertSpeechRecognitionLauncher() = default;
LitertSpeechRecognitionLauncher::~LitertSpeechRecognitionLauncher() = default;

void LitertSpeechRecognitionLauncher::BindSpeechRecognitionContext(
    mojo::PendingReceiver<media::mojom::SpeechRecognitionContext> receiver) {
  if (state_ == State::kReady) {
    service_->BindSpeechRecognitionContext(std::move(receiver));
    return;
  }
  pending_contexts_.push_back(std::move(receiver));
  if (state_ == State::kIdle) {
    Launch();
  }
}

void LitertSpeechRecognitionLauncher::Launch() {
  state_ = State::kLoading;
  LOG(WARNING) << "LitertSpeechRecognition: starting, model "
               << local_ai::GetOnDeviceSpeechLitertModelDir() << ", threads "
               << GetLitertThreads();
  content::ServiceProcessHost::Launch<
      local_ai::mojom::LitertSpeechRecognitionService>(
      service_.BindNewPipeAndPassReceiver(),
      content::ServiceProcessHost::Options()
          .WithDisplayName(IDS_ON_DEVICE_SPEECH_RECOGNITION_TASK_MANAGER_TITLE)
          .Pass());
  // service_ is a member, so its handlers cannot outlive `this`. Idle means
  // no reply is pending and no context is bound through the remote.
  service_.set_disconnect_handler(base::BindOnce(
      &LitertSpeechRecognitionLauncher::Stop, base::Unretained(this)));
  service_.set_idle_handler(
      kIdleTimeout, base::BindRepeating(&LitertSpeechRecognitionLauncher::Stop,
                                        base::Unretained(this)));
  // Bound weakly: Stop() drops a reply from an earlier process.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&OpenLitertFiles,
                     local_ai::GetOnDeviceSpeechLitertModelDir()),
      base::BindOnce(&LitertSpeechRecognitionLauncher::OnFilesOpened,
                     weak_factory_.GetWeakPtr()));
}

void LitertSpeechRecognitionLauncher::OnFilesOpened(
    local_ai::mojom::LitertAsrModelFilesPtr files) {
  if (!files) {
    Stop();
    return;
  }
  // The reply is owned by service_, a member, so it cannot outlive `this`.
  service_->Init(std::move(files), GetLitertThreads(),
                 base::BindOnce(&LitertSpeechRecognitionLauncher::OnInit,
                                base::Unretained(this)));
}

void LitertSpeechRecognitionLauncher::OnInit(bool success) {
  if (!success) {
    LOG(ERROR) << "LitertSpeechRecognition: the model did not load";
    Stop();
    return;
  }
  state_ = State::kReady;
  for (auto& receiver : pending_contexts_) {
    service_->BindSpeechRecognitionContext(std::move(receiver));
  }
  pending_contexts_.clear();
}

void LitertSpeechRecognitionLauncher::Stop() {
  weak_factory_.InvalidateWeakPtrs();
  service_.reset();
  pending_contexts_.clear();
  state_ = State::kIdle;
}

// -------------------------------------------------
// BraveSpeechRecognitionService

BraveSpeechRecognitionService::BraveSpeechRecognitionService() = default;
BraveSpeechRecognitionService::~BraveSpeechRecognitionService() = default;

void BraveSpeechRecognitionService::BindSpeechRecognitionContext(
    mojo::PendingReceiver<media::mojom::SpeechRecognitionContext> receiver) {
  LitertSpeechRecognitionLauncher::Get()->BindSpeechRecognitionContext(
      std::move(receiver));
}

void BraveSpeechRecognitionService::BindAudioSourceSpeechRecognitionContext(
    mojo::PendingReceiver<media::mojom::AudioSourceSpeechRecognitionContext>
        receiver) {}

}  // namespace speech
