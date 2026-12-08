/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/speech/on_device_speech_synthesis_onnx_controller.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "brave/browser/background_web_contents/background_web_contents_factory.h"
#include "brave/components/local_ai/core/url_constants.h"
#include "brave/components/local_ai/core/utils.h"
#include "brave/grit/brave_generated_resources.h"
#include "brave/services/speech_synthesis/utterance_player.h"
#include "content/public/browser/audio_service.h"
#include "content/public/browser/tts_controller.h"
#include "services/network/public/mojom/web_sandbox_flags.mojom.h"
#include "url/gurl.h"

namespace speech {

namespace {

// The ONNX model folder. When it is set, the ONNX voices are on.
constexpr char kOnnxDirSwitch[] = "brave-tts-onnx-dir";
// Seconds with no utterance before the worker stops, as for the LiteRT
// service. 0 keeps it.
constexpr char kIdleSecondsSwitch[] = "brave-tts-idle-seconds";
constexpr int kDefaultIdleSeconds = 60;
constexpr int kMaxStarts = 3;
constexpr char kVoiceSuffix[] = ".safetensors";
constexpr base::TimeDelta kSilentOutputIdleTime = base::Seconds(10);

base::TimeDelta GetIdleTimeout() {
  int seconds = 0;
  if (base::StringToInt(
          base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
              kIdleSecondsSwitch),
          &seconds) &&
      seconds >= 0) {
    return base::Seconds(seconds);
  }
  return base::Seconds(kDefaultIdleSeconds);
}

base::FilePath GetOnnxDir() {
  return base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
      kOnnxDirSwitch);
}

mojo::PendingRemote<media::mojom::AudioStreamFactory> BindAudioStreamFactory() {
  mojo::PendingRemote<media::mojom::AudioStreamFactory> factory;
  content::GetAudioServiceStreamFactoryBinder().Run(
      factory.InitWithNewPipeAndPassReceiver());
  return factory;
}

// "alba" -> "Alba", "peter_yearsley" -> "Peter Yearsley".
std::string TitleCase(const std::string& id) {
  std::string name = id;
  bool word_start = true;
  for (char& c : name) {
    if (c == '_') {
      c = ' ';
      word_start = true;
    } else if (word_start) {
      c = base::ToUpperASCII(c);
      word_start = false;
    }
  }
  return name;
}

// <dir>/<voice>.safetensors and <dir>/voices/<voice>.safetensors.
std::vector<std::pair<std::string, base::FilePath>> FindVoiceFiles(
    const base::FilePath& dir) {
  std::vector<std::pair<std::string, base::FilePath>> voices;
  for (const base::FilePath& folder : {dir, dir.AppendASCII("voices")}) {
    base::FileEnumerator files(folder, /*recursive=*/false,
                               base::FileEnumerator::FILES,
                               FILE_PATH_LITERAL("*.safetensors"));
    for (base::FilePath path = files.Next(); !path.empty();
         path = files.Next()) {
      const std::string name = path.BaseName().AsUTF8Unsafe();
      voices.emplace_back(name.substr(0, name.size() - strlen(kVoiceSuffix)),
                          path);
    }
  }
  std::sort(voices.begin(), voices.end());
  return voices;
}

// Runs on a ThreadPool sequence that may block.
std::vector<std::string> ReadVoiceIds(const base::FilePath& dir) {
  std::vector<std::string> ids;
  for (const auto& [id, path] : FindVoiceFiles(dir)) {
    ids.push_back(id);
  }
  return ids;
}

// Runs on a ThreadPool sequence that may block. The graphs are in
// <dir>/onnx_models/ (the layout of the export scripts) or in <dir>/.
local_ai::mojom::OrtTtsModelFilesPtr ReadModelFiles(const base::FilePath& dir) {
  const base::FilePath graphs =
      base::DirectoryExists(dir.AppendASCII("onnx_models"))
          ? dir.AppendASCII("onnx_models")
          : dir;
  auto read = [](const base::FilePath& path) {
    std::optional<mojo_base::BigBuffer> buffer =
        local_ai::ReadFileToBigBuffer(path);
    if (!buffer) {
      LOG(ERROR) << "OnDeviceSpeechSynthesisOnnx: cannot read " << path;
    }
    return buffer;
  };
  auto read_optional = [](const base::FilePath& path) {
    return base::PathExists(path) ? local_ai::ReadFileToBigBuffer(path)
                                  : std::nullopt;
  };
  auto files = local_ai::mojom::OrtTtsModelFiles::New();
  auto text_conditioner = read(graphs.AppendASCII("text_conditioner.onnx"));
  auto flow_lm = read(graphs.AppendASCII("flow_lm_transformer.onnx"));
  auto flow_net = read(graphs.AppendASCII("flow_net.onnx"));
  auto mimi_decoder = read(graphs.AppendASCII("mimi_decoder.onnx"));
  auto latent_stats = read(graphs.AppendASCII("latent_stats.json"));
  auto tokenizer = read(dir.AppendASCII("tokenizer.json"));
  if (!text_conditioner || !flow_lm || !flow_net || !mimi_decoder ||
      !latent_stats || !tokenizer) {
    return nullptr;
  }
  files->text_conditioner = std::move(*text_conditioner);
  files->text_conditioner_data =
      read_optional(graphs.AppendASCII("text_conditioner.onnx.data"));
  files->flow_lm = std::move(*flow_lm);
  files->flow_lm_data =
      read_optional(graphs.AppendASCII("flow_lm_transformer.onnx.data"));
  files->flow_net = std::move(*flow_net);
  files->flow_net_data =
      read_optional(graphs.AppendASCII("flow_net.onnx.data"));
  files->mimi_decoder = std::move(*mimi_decoder);
  files->mimi_decoder_data =
      read_optional(graphs.AppendASCII("mimi_decoder.onnx.data"));
  files->latent_stats = std::move(*latent_stats);
  files->tokenizer = std::move(*tokenizer);
  for (const auto& [id, path] : FindVoiceFiles(dir)) {
    auto state = read(path);
    if (!state) {
      return nullptr;
    }
    files->voices.push_back(
        local_ai::mojom::OrtTtsVoice::New(id, std::move(*state)));
  }
  if (files->voices.empty()) {
    LOG(ERROR) << "OnDeviceSpeechSynthesisOnnx: no voices in " << dir;
    return nullptr;
  }
  return files;
}

}  // namespace

// One utterance. The worker sends its audio; the player plays it and gives
// the events to the client (the engine delegate).
class OnDeviceSpeechSynthesisOnnxController::Utterance
    : public local_ai::mojom::TtsPlayback,
      public local_ai::mojom::OrtTtsSink {
 public:
  Utterance(OnDeviceSpeechSynthesisOnnxController* owner,
            int id,
            std::string text,
            std::string voice_id,
            float volume,
            mojo::PendingReceiver<local_ai::mojom::TtsPlayback> playback,
            mojo::PendingRemote<local_ai::mojom::TtsPlaybackClient> client)
      : owner_(owner),
        id_(id),
        text_(std::move(text)),
        voice_id_(std::move(voice_id)),
        playback_(this, std::move(playback)),
        client_(std::move(client)) {
    // The owner keeps `this` until FinishUtterance() runs, so the handlers
    // cannot outlive it.
    playback_.set_disconnect_handler(
        base::BindOnce(&Utterance::Finish, base::Unretained(this)));
    client_.set_disconnect_handler(
        base::BindOnce(&Utterance::Finish, base::Unretained(this)));
    // The stream opens now, so that it is ready for the first piece.
    player_ = std::make_unique<speech_synthesis::UtterancePlayer>(
        BindAudioStreamFactory(), volume,
        base::BindOnce(&Utterance::OnPlaybackStarted, base::Unretained(this)),
        base::BindRepeating(&Utterance::OnPlaybackWord, base::Unretained(this)),
        base::BindOnce(&Utterance::OnPlaybackEnded, base::Unretained(this)));
  }
  ~Utterance() override = default;

  bool sent() const { return sink_.is_bound(); }

  // Sends the utterance to the worker.
  void Send(local_ai::mojom::SpeechSynthesisWorker& worker) {
    auto sink = sink_.BindNewPipeAndPassRemote();
    sink_.set_disconnect_handler(
        base::BindOnce(&Utterance::OnSinkDisconnected, base::Unretained(this)));
    worker.Synthesize(text_, voice_id_, std::move(sink));
  }

  void Fail() {
    if (!finished_ && client_.is_bound()) {
      client_->OnError();
    }
    Finish();
  }

  // local_ai::mojom::TtsPlayback:
  void Pause() override { player_->Pause(); }
  void Resume() override { player_->Resume(); }

  // local_ai::mojom::OrtTtsSink:
  void OnPiece(local_ai::mojom::OrtTtsPiecePtr piece) override {
    std::vector<speech_synthesis::UtterancePlayer::Word> words;
    for (const auto& word : piece->words) {
      if (word->end_char < word->start_char) {
        sink_.ReportBadMessage("A word ends before it starts.");
        return;
      }
      words.push_back({word->start_char, word->end_char, word->start_sec});
    }
    player_->AddChunk(std::move(piece->samples), std::move(words));
  }
  void OnFinished(bool success) override {
    synthesis_done_ = true;
    sink_.reset();
    if (!success) {
      Fail();
      return;
    }
    // OnPlaybackEnded() runs when the queued audio played.
    player_->MarkEnd();
  }

 private:
  void OnSinkDisconnected() {
    if (!synthesis_done_) {
      // The worker went away.
      Fail();
    }
  }
  void OnPlaybackStarted() { client_->OnStart(); }
  void OnPlaybackWord(uint32_t start_char, uint32_t end_char) {
    client_->OnWord(start_char, end_char);
  }
  void OnPlaybackEnded() {
    client_->OnEnd();
    Finish();
  }
  void Finish() {
    if (finished_) {
      return;
    }
    finished_ = true;
    // Stops the audio now. The owner deletes `this` later.
    player_.reset();
    owner_->FinishUtterance(id_);
  }

  const raw_ptr<OnDeviceSpeechSynthesisOnnxController> owner_;
  const int id_;
  const std::string text_;
  const std::string voice_id_;
  bool synthesis_done_ = false;
  bool finished_ = false;
  mojo::Receiver<local_ai::mojom::TtsPlayback> playback_;
  mojo::Remote<local_ai::mojom::TtsPlaybackClient> client_;
  mojo::Receiver<local_ai::mojom::OrtTtsSink> sink_{this};
  std::unique_ptr<speech_synthesis::UtterancePlayer> player_;
};

// static
OnDeviceSpeechSynthesisOnnxController*
OnDeviceSpeechSynthesisOnnxController::Get() {
  static base::NoDestructor<OnDeviceSpeechSynthesisOnnxController> instance;
  return instance.get();
}

// static
bool OnDeviceSpeechSynthesisOnnxController::IsEnabled() {
  return !GetOnnxDir().empty();
}

OnDeviceSpeechSynthesisOnnxController::OnDeviceSpeechSynthesisOnnxController()
    : dir_(GetOnnxDir()) {}

OnDeviceSpeechSynthesisOnnxController::
    ~OnDeviceSpeechSynthesisOnnxController() = default;

void OnDeviceSpeechSynthesisOnnxController::EnsureVoices() {
  if (!IsEnabled() || voices_requested_) {
    return;
  }
  voices_requested_ = true;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ReadVoiceIds, dir_),
      base::BindOnce(&OnDeviceSpeechSynthesisOnnxController::OnVoicesRead,
                     weak_factory_.GetWeakPtr()));
}

void OnDeviceSpeechSynthesisOnnxController::StartWorker() {
  ++start_count_;
  state_ = State::kStarting;
  VLOG(1) << "OnDeviceSpeechSynthesisOnnx: starting the worker";
  // The page must be cross-origin isolated for the Wasm threads, so it has
  // no sandbox flags, as the speech recognition worker.
  background_web_contents::CreateBackgroundWebContents(
      GURL(local_ai::kOnDeviceSpeechSynthesisWorkerURL),
      IDS_ON_DEVICE_SPEECH_SYNTHESIS_ONNX_TASK_MANAGER_TITLE,
      network::mojom::WebSandboxFlags::kNone, weak_factory_.GetWeakPtr(),
      base::BindOnce(
          &OnDeviceSpeechSynthesisOnnxController::OnBackgroundContentsCreated,
          weak_factory_.GetWeakPtr()));
}

void OnDeviceSpeechSynthesisOnnxController::StopWorker() {
  idle_timer_.Stop();
  if (state_ == State::kIdle) {
    return;
  }
  VLOG(1) << "OnDeviceSpeechSynthesisOnnx: stopping the worker";
  state_ = State::kIdle;
  worker_.reset();
  host_receiver_.reset();
  profile_observation_.Reset();
  otr_profile_ = nullptr;
  // The page can call this from its own destruction, so delete it later.
  if (background_contents_) {
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(background_contents_));
  }
}

void OnDeviceSpeechSynthesisOnnxController::MaybeStartIdleTimer() {
  const base::TimeDelta timeout = GetIdleTimeout();
  if (!utterances_.empty() || state_ == State::kIdle || timeout.is_zero()) {
    return;
  }
  // The timer is a member, so its task cannot outlive `this`.
  idle_timer_.Start(
      FROM_HERE, timeout,
      base::BindOnce(&OnDeviceSpeechSynthesisOnnxController::StopWorker,
                     base::Unretained(this)));
}

void OnDeviceSpeechSynthesisOnnxController::OnVoicesRead(
    std::vector<std::string> voice_ids) {
  voices_.clear();
  for (const std::string& id : voice_ids) {
    voices_.push_back(local_ai::mojom::TtsVoice::New(
        kVoiceIdPrefix + id, TitleCase(id) + " (English, ONNX)", "en-US"));
  }
  VLOG(1) << "OnDeviceSpeechSynthesisOnnx: " << voices_.size() << " voices in "
          << dir_;
  content::TtsController::GetInstance()->VoicesChanged();
}

void OnDeviceSpeechSynthesisOnnxController::OnBackgroundContentsCreated(
    std::unique_ptr<background_web_contents::BackgroundWebContents> contents,
    Profile* otr_profile) {
  if (state_ != State::kStarting) {
    // Stopped while the page was made. `contents` goes away.
    return;
  }
  if (!contents || !otr_profile) {
    Fail();
    return;
  }
  background_contents_ = std::move(contents);
  otr_profile_ = otr_profile;
  profile_observation_.Observe(otr_profile);
}

void OnDeviceSpeechSynthesisOnnxController::BindWorkerHost(
    mojo::PendingReceiver<local_ai::mojom::SpeechSynthesisWorkerHost>
        receiver) {
  // The page is not trusted and can ask again: replace the old connection.
  host_receiver_.reset();
  host_receiver_.Bind(std::move(receiver));
}

void OnDeviceSpeechSynthesisOnnxController::RegisterWorker(
    mojo::PendingRemote<local_ai::mojom::SpeechSynthesisWorker> worker) {
  if (state_ != State::kStarting || worker_.is_bound()) {
    return;
  }
  worker_.Bind(std::move(worker));
  // worker_ is a member, so its handler cannot outlive `this`.
  worker_.set_disconnect_handler(base::BindOnce(
      &OnDeviceSpeechSynthesisOnnxController::Fail, base::Unretained(this)));
  state_ = State::kLoading;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ReadModelFiles, dir_),
      base::BindOnce(&OnDeviceSpeechSynthesisOnnxController::OnModelFilesRead,
                     weak_factory_.GetWeakPtr()));
}

void OnDeviceSpeechSynthesisOnnxController::OnModelFilesRead(
    local_ai::mojom::OrtTtsModelFilesPtr files) {
  if (state_ != State::kLoading) {
    // Stopped while the files were read.
    return;
  }
  if (!files) {
    Fail();
    return;
  }
  // The reply is owned by worker_, a member, so it cannot outlive `this`.
  worker_->Init(
      std::move(files),
      base::BindOnce(&OnDeviceSpeechSynthesisOnnxController::OnWorkerInit,
                     base::Unretained(this)));
}

void OnDeviceSpeechSynthesisOnnxController::OnWorkerInit(bool success) {
  if (!success) {
    LOG(ERROR) << "OnDeviceSpeechSynthesisOnnx: the worker cannot load "
               << dir_;
    Fail();
    return;
  }
  state_ = State::kReady;
  start_count_ = 0;
  SendPending();
  MaybeStartIdleTimer();
}

void OnDeviceSpeechSynthesisOnnxController::Synthesize(
    const std::string& text,
    const std::string& voice_id,
    float volume,
    mojo::PendingReceiver<local_ai::mojom::TtsPlayback> playback,
    mojo::PendingRemote<local_ai::mojom::TtsPlaybackClient> client) {
  EnsureVoices();
  if (!IsEnabled() || !base::StartsWith(voice_id, kVoiceIdPrefix)) {
    // Dropping `client` reports the failure.
    return;
  }
  if (state_ == State::kIdle) {
    if (start_count_ >= kMaxStarts) {
      return;
    }
    StartWorker();
  }
  idle_timer_.Stop();
  KeepAudioOutputOpen();
  const int id = next_utterance_id_++;
  utterances_.emplace(
      id, std::make_unique<Utterance>(
              this, id, text, voice_id.substr(strlen(kVoiceIdPrefix)), volume,
              std::move(playback), std::move(client)));
  if (state_ == State::kReady) {
    SendPending();
  }
}

void OnDeviceSpeechSynthesisOnnxController::SendPending() {
  for (auto& [id, utterance] : utterances_) {
    if (!utterance->sent()) {
      utterance->Send(*worker_);
    }
  }
}

void OnDeviceSpeechSynthesisOnnxController::Fail() {
  LOG(ERROR) << "OnDeviceSpeechSynthesisOnnx: the worker failed";
  FailUtterances();
  StopWorker();
}

void OnDeviceSpeechSynthesisOnnxController::FailUtterances() {
  std::vector<Utterance*> failed;
  for (auto& [id, utterance] : utterances_) {
    failed.push_back(utterance.get());
  }
  for (Utterance* utterance : failed) {
    utterance->Fail();
  }
}

void OnDeviceSpeechSynthesisOnnxController::FinishUtterance(int id) {
  const auto it = utterances_.find(id);
  if (it == utterances_.end()) {
    return;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(it->second));
  utterances_.erase(it);
  MaybeScheduleSilentOutputClose();
  MaybeStartIdleTimer();
}

void OnDeviceSpeechSynthesisOnnxController::KeepAudioOutputOpen() {
  silent_output_timer_.Stop();
  if (!silent_output_) {
    silent_output_ = std::make_unique<speech_synthesis::SilentAudioOutput>(
        BindAudioStreamFactory());
  }
  MaybeScheduleSilentOutputClose();
}

void OnDeviceSpeechSynthesisOnnxController::MaybeScheduleSilentOutputClose() {
  if (!utterances_.empty() || !silent_output_) {
    return;
  }
  // The timer is a member, so its task cannot outlive `this`.
  silent_output_timer_.Start(
      FROM_HERE, kSilentOutputIdleTime,
      base::BindOnce(
          [](OnDeviceSpeechSynthesisOnnxController* self) {
            self->silent_output_.reset();
          },
          base::Unretained(this)));
}

void OnDeviceSpeechSynthesisOnnxController::OnBackgroundContentsDestroyed(
    background_web_contents::BackgroundWebContents::DestroyReason reason) {
  LOG(ERROR) << "OnDeviceSpeechSynthesisOnnx: the worker page went away";
  // Runs inside BackgroundWebContents::NotifyDestroyed(), which expects the
  // delegate to delete the page. Fail() deletes it in a later task.
  Fail();
}

void OnDeviceSpeechSynthesisOnnxController::OnProfileWillBeDestroyed(
    Profile* profile) {
  // The browser shuts down, or the guest profile goes away: not a failure.
  if (profile == otr_profile_) {
    FailUtterances();
    StopWorker();
  }
}

}  // namespace speech
