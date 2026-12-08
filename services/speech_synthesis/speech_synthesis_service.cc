/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/services/speech_synthesis/speech_synthesis_service.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/ref_counted.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/synchronization/atomic_flag.h"
#include "base/task/bind_post_task.h"
#include "base/task/thread_pool.h"

namespace speech_synthesis {

namespace {

constexpr uint32_t kMaxThreads = 8;

// The silent output stays open this long after the last utterance: long
// enough for the next utterance of a queue or the next Speedreader paragraph,
// short enough to let the audio device rest.
constexpr base::TimeDelta kSilentOutputIdleTime = base::Seconds(10);

// "peter_yearsley" -> "Peter Yearsley (PocketTTS)".
std::string GetDisplayName(const std::string& voice_id) {
  std::string name = voice_id;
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
  return name + " (PocketTTS)";
}

}  // namespace

SpeechSynthesisService::EngineHost::EngineHost() = default;
SpeechSynthesisService::EngineHost::~EngineHost() = default;

std::optional<std::vector<std::string>>
SpeechSynthesisService::EngineHost::Load(PocketTtsFiles files,
                                         int num_threads,
                                         int decoder_threads) {
  if (engine_) {
    // A later language: keep the decoder.
    if (!engine_->LoadLanguage(std::move(files))) {
      return std::nullopt;
    }
    return engine_->GetVoiceIds();
  }
  engine_ =
      PocketTtsEngine::Create(std::move(files), num_threads, decoder_threads);
  if (!engine_) {
    return std::nullopt;
  }
  return engine_->GetVoiceIds();
}

void SpeechSynthesisService::EngineHost::Synthesize(
    const std::u16string& text,
    const std::string& voice_id,
    scoped_refptr<CancelFlag> cancelled,
    PocketTtsEngine::ChunkCallback on_chunk,
    PocketTtsEngine::DoneCallback on_done) {
  if (!engine_) {
    std::move(on_done).Run(false);
    return;
  }
  engine_->Synthesize(text, voice_id, std::move(cancelled), std::move(on_chunk),
                      std::move(on_done));
}

SpeechSynthesisService::Job::Job() = default;
SpeechSynthesisService::Job::~Job() = default;

SpeechSynthesisService::SpeechSynthesisService(
    mojo::PendingReceiver<local_ai::mojom::SpeechSynthesisService> receiver)
    : receiver_(this, std::move(receiver)),
      engine_host_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_BLOCKING})) {
  playback_receivers_.set_disconnect_handler(base::BindRepeating(
      &SpeechSynthesisService::OnPlaybackDisconnected, base::Unretained(this)));
}

SpeechSynthesisService::~SpeechSynthesisService() {
  for (auto& [id, job] : jobs_) {
    job->cancelled->data.Set();
  }
}

void SpeechSynthesisService::LoadModel(
    local_ai::mojom::PocketTtsModelFilesPtr files,
    uint32_t num_threads,
    uint32_t decoder_threads,
    LoadModelCallback callback) {
  if (!files) {
    std::move(callback).Run(false, {});
    return;
  }
  PocketTtsFiles engine_files;
  engine_files.flow_lm = std::move(files->flow_lm);
  engine_files.streaming_decoder = std::move(files->streaming_decoder);
  engine_files.token_embeddings = std::move(files->token_embeddings);
  engine_files.input_projection = std::move(files->input_projection);
  engine_files.bos_input = std::move(files->bos_input);
  engine_files.emb_std = std::move(files->emb_std);
  engine_files.emb_mean = std::move(files->emb_mean);
  if (files->text_rules) {
    TextRules& rules = engine_files.text_rules;
    rules.remove_semicolons = files->text_rules->remove_semicolons;
    rules.capitalize_first_letter = files->text_rules->capitalize_first_letter;
    rules.append_terminal_punctuation =
        files->text_rules->append_terminal_punctuation;
    rules.replace_characters.clear();
    for (const auto& [from, to] : files->text_rules->replace_characters) {
      const std::u16string key = base::UTF8ToUTF16(from);
      if (key.size() == 1) {
        rules.replace_characters[key[0]] = base::UTF8ToUTF16(to);
      }
    }
  }
  engine_files.tokenizer = std::move(files->tokenizer);
  for (auto& voice : files->voices) {
    engine_files.voices.emplace_back(voice->voice_id, std::move(voice->file));
  }
  engine_host_.AsyncCall(&EngineHost::Load)
      .WithArgs(std::move(engine_files),
                static_cast<int>(std::clamp(num_threads, 1u, kMaxThreads)),
                static_cast<int>(std::min(decoder_threads, kMaxThreads)))
      .Then(base::BindOnce(&SpeechSynthesisService::OnModelLoaded,
                           weak_factory_.GetWeakPtr(), std::move(callback)));
}

void SpeechSynthesisService::OnModelLoaded(
    LoadModelCallback callback,
    std::optional<std::vector<std::string>> voice_ids) {
  if (!voice_ids) {
    std::move(callback).Run(false, {});
    return;
  }
  std::vector<local_ai::mojom::TtsVoicePtr> voices;
  for (const std::string& id : *voice_ids) {
    voices.push_back(
        local_ai::mojom::TtsVoice::New(id, GetDisplayName(id), "en-US"));
  }
  std::move(callback).Run(true, std::move(voices));
}

void SpeechSynthesisService::KeepAudioOutputOpen(
    mojo::PendingRemote<media::mojom::AudioStreamFactory> factory) {
  if (!silent_output_) {
    silent_output_ = std::make_unique<SilentAudioOutput>(std::move(factory));
  }
  MaybeScheduleSilentOutputClose();
}

void SpeechSynthesisService::Synthesize(
    const std::string& text,
    const std::string& voice_id,
    float volume,
    mojo::PendingRemote<media::mojom::AudioStreamFactory> factory,
    mojo::PendingReceiver<local_ai::mojom::TtsPlayback> playback,
    mojo::PendingRemote<local_ai::mojom::TtsPlaybackClient> client,
    SynthesizeCallback callback) {
  silent_output_timer_.Stop();
  const int job_id = next_job_id_++;
  auto job = std::make_unique<Job>();
  job->done = std::move(callback);
  job->client.Bind(std::move(client));
  // receiver_ and the jobs are members, so the handlers cannot outlive `this`.
  job->client.set_disconnect_handler(base::BindOnce(
      &SpeechSynthesisService::CancelJob, base::Unretained(this), job_id));
  job->playback_id = playback_receivers_.Add(this, std::move(playback), job_id);
  job->cancelled = base::MakeRefCounted<CancelFlag>();
  // The stream opens now, so it is ready when the first chunk comes.
  job->player = std::make_unique<UtterancePlayer>(
      std::move(factory), volume,
      base::BindOnce(&SpeechSynthesisService::OnPlaybackStarted,
                     weak_factory_.GetWeakPtr(), job_id),
      base::BindRepeating(&SpeechSynthesisService::OnPlaybackWord,
                          weak_factory_.GetWeakPtr(), job_id),
      base::BindOnce(&SpeechSynthesisService::OnPlaybackEnded,
                     weak_factory_.GetWeakPtr(), job_id));
  scoped_refptr<CancelFlag> cancelled = job->cancelled;
  jobs_.emplace(job_id, std::move(job));

  // The engine runs the chunk and done callbacks on one sequence, in order.
  // They come back to this sequence in that order.
  engine_host_.AsyncCall(&EngineHost::Synthesize)
      .WithArgs(base::UTF8ToUTF16(text), voice_id, std::move(cancelled),
                base::BindPostTaskToCurrentDefault(
                    base::BindRepeating(&SpeechSynthesisService::OnChunk,
                                        weak_factory_.GetWeakPtr(), job_id)),
                base::BindPostTaskToCurrentDefault(
                    base::BindOnce(&SpeechSynthesisService::OnSynthesisDone,
                                   weak_factory_.GetWeakPtr(), job_id)));
}

void SpeechSynthesisService::Pause() {
  if (Job* job = FindJob(playback_receivers_.current_context())) {
    job->player->Pause();
  }
}

void SpeechSynthesisService::Resume() {
  if (Job* job = FindJob(playback_receivers_.current_context())) {
    job->player->Resume();
  }
}

void SpeechSynthesisService::OnChunk(int job_id, PocketTtsEngine::Chunk chunk) {
  static_assert(PocketTtsEngine::kSampleRate == UtterancePlayer::kSampleRate);
  if (Job* job = FindJob(job_id)) {
    std::vector<UtterancePlayer::Word> words;
    for (const PocketTtsEngine::Word& word : chunk.words) {
      words.push_back({word.start_char, word.end_char, word.start_sec});
    }
    job->player->AddChunk(std::move(chunk.samples), std::move(words));
  }
}

void SpeechSynthesisService::OnSynthesisDone(int job_id, bool success) {
  Job* job = FindJob(job_id);
  if (!job) {
    return;
  }
  if (!success) {
    job->client->OnError();
    FinishJob(job_id);
    return;
  }
  // OnPlaybackEnded() runs when the queued audio played.
  job->player->MarkEnd();
}

void SpeechSynthesisService::OnPlaybackStarted(int job_id) {
  if (Job* job = FindJob(job_id)) {
    job->client->OnStart();
  }
}

void SpeechSynthesisService::OnPlaybackWord(int job_id,
                                            uint32_t start_char,
                                            uint32_t end_char) {
  if (Job* job = FindJob(job_id)) {
    job->client->OnWord(start_char, end_char);
  }
}

void SpeechSynthesisService::OnPlaybackEnded(int job_id) {
  if (Job* job = FindJob(job_id)) {
    job->client->OnEnd();
    FinishJob(job_id);
  }
}

void SpeechSynthesisService::OnPlaybackDisconnected() {
  CancelJob(playback_receivers_.current_context());
}

void SpeechSynthesisService::CancelJob(int job_id) {
  if (Job* job = FindJob(job_id)) {
    // The engine checks the flag at each frame.
    job->cancelled->data.Set();
    FinishJob(job_id);
  }
}

void SpeechSynthesisService::FinishJob(int job_id) {
  const auto it = jobs_.find(job_id);
  CHECK(it != jobs_.end());
  std::unique_ptr<Job> job = std::move(it->second);
  jobs_.erase(it);
  playback_receivers_.Remove(job->playback_id);
  std::move(job->done).Run();
  MaybeScheduleSilentOutputClose();
  // `job` goes away here. Its player stops the stream.
}

void SpeechSynthesisService::MaybeScheduleSilentOutputClose() {
  if (!jobs_.empty() || !silent_output_) {
    return;
  }
  // The timer is a member, so its task cannot outlive `this`.
  silent_output_timer_.Start(
      FROM_HERE, kSilentOutputIdleTime,
      base::BindOnce(&SpeechSynthesisService::CloseSilentOutput,
                     base::Unretained(this)));
}

void SpeechSynthesisService::CloseSilentOutput() {
  silent_output_.reset();
}

SpeechSynthesisService::Job* SpeechSynthesisService::FindJob(int job_id) {
  const auto it = jobs_.find(job_id);
  return it == jobs_.end() ? nullptr : it->second.get();
}

}  // namespace speech_synthesis
