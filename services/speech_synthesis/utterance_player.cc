/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/services/speech_synthesis/utterance_player.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/services/readaloud/audio_renderer/read_aloud_audio_renderer.h"
#include "chrome/services/readaloud/audio_segment_queue.h"
#include "chrome/services/readaloud/decoded_audio_segment.h"
#include "media/audio/audio_device_description.h"
#include "media/base/audio_buffer.h"
#include "media/base/audio_bus.h"
#include "media/base/audio_parameters.h"
#include "media/base/channel_layout.h"
#include "services/audio/public/cpp/output_device.h"

namespace speech_synthesis {

namespace {

// 10 ms of audio for each audio callback, as Chromium's Read Aloud. With
// 20 ms, the output delay was 60 ms (fake output) and 62 ms (a USB display);
// with 10 ms, 30 ms and 42 ms.
constexpr int kBufferFrames = PocketTtsEngine::kSampleRate / 100;

// How often the player checks the media time for the next word. The media
// time moves once for each audio callback (10 ms).
constexpr base::TimeDelta kWordCheckInterval = base::Milliseconds(10);

media::AudioParameters GetOutputParameters() {
  return media::AudioParameters(media::AudioParameters::AUDIO_PCM_LOW_LATENCY,
                                media::ChannelLayoutConfig::Mono(),
                                PocketTtsEngine::kSampleRate, kBufferFrames);
}

}  // namespace

SilentAudioOutput::SilentAudioOutput(
    mojo::PendingRemote<media::mojom::AudioStreamFactory> factory)
    : output_device_(std::make_unique<audio::OutputDevice>(
          std::move(factory),
          GetOutputParameters(),
          this,
          media::AudioDeviceDescription::kDefaultDeviceId)) {
  output_device_->SetVolume(0.0);
  output_device_->Play();
}

SilentAudioOutput::~SilentAudioOutput() {
  // Join the audio thread before `this` goes away.
  output_device_.reset();
}

int SilentAudioOutput::Render(base::TimeDelta delay,
                              base::TimeTicks delay_timestamp,
                              const media::AudioGlitchInfo& glitch_info,
                              media::AudioBus* dest) {
  dest->Zero();
  return dest->frames();
}

void SilentAudioOutput::OnRenderError() {}

UtterancePlayer::UtterancePlayer(
    mojo::PendingRemote<media::mojom::AudioStreamFactory> factory,
    float volume,
    base::OnceClosure on_start,
    WordCallback on_word,
    base::OnceClosure on_end)
    : on_start_(std::move(on_start)),
      on_word_(std::move(on_word)),
      on_end_(std::move(on_end)),
      queue_(std::make_unique<readaloud::AudioSegmentQueue>()),
      renderer_(std::make_unique<readaloud::ReadAloudAudioRenderer>()) {
  const media::AudioParameters params = GetOutputParameters();
  // The parameters are constant and valid, and the queue exists.
  CHECK(renderer_->Initialize(params, queue_.get()));
  renderer_->SetEndOfStreamCallback(base::BindRepeating(
      &UtterancePlayer::OnEndOfStream, weak_factory_.GetWeakPtr()));
  output_device_ = std::make_unique<audio::OutputDevice>(
      std::move(factory), params, renderer_.get(),
      media::AudioDeviceDescription::kDefaultDeviceId);
  output_device_->SetVolume(std::clamp(volume, 0.0f, 1.0f));
  output_device_->Play();
  // The timer is a member, so its task cannot outlive `this`.
  word_timer_.Start(FROM_HERE, kWordCheckInterval,
                    base::BindRepeating(&UtterancePlayer::SendAudibleWords,
                                        base::Unretained(this)));
}

UtterancePlayer::~UtterancePlayer() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Join the audio thread before the renderer and the queue go away.
  output_device_.reset();
}

void UtterancePlayer::AddChunk(PocketTtsEngine::Chunk chunk) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  for (const PocketTtsEngine::Word& word : chunk.words) {
    // The engine sends the words in order. Keep the order also if it does
    // not.
    auto it = std::upper_bound(words_.begin(), words_.end(), word.start_sec,
                               [](float start_sec, const auto& other) {
                                 return start_sec < other.start_sec;
                               });
    words_.insert(it, word);
  }
  if (chunk.samples.empty()) {
    // The queue takes no segment without audio.
    return;
  }
  if (queued_duration_.is_zero()) {
    VLOG(1) << "UtterancePlayer: first audio "
            << (base::TimeTicks::Now() - created_).InMilliseconds()
            << " ms after the player was made";
  }
  std::unique_ptr<media::AudioBus> bus =
      media::AudioBus::Create(1, static_cast<int>(chunk.samples.size()));
  std::ranges::copy(chunk.samples, bus->channel(0).begin());
  scoped_refptr<media::AudioBuffer> buffer = media::AudioBuffer::CopyFrom(
      media::CHANNEL_LAYOUT_MONO, PocketTtsEngine::kSampleRate,
      queued_duration_, bus.get());
  queued_duration_ += buffer->duration();
  if (!queue_->Push(base::MakeRefCounted<readaloud::DecodedAudioSegment>(
          std::move(buffer)))) {
    LOG(ERROR) << "UtterancePlayer: the audio queue is full";
  }
}

void UtterancePlayer::MarkEnd() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The renderer runs the end-of-stream callback also when all the audio
  // already played.
  renderer_->MarkEndOfStream();
}

void UtterancePlayer::Pause() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  output_device_->Pause();
  // The media time does not move while the output is paused.
  word_timer_.Stop();
}

void UtterancePlayer::Resume() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  output_device_->Play();
  word_timer_.Reset();
}

void UtterancePlayer::SendAudibleWords() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const base::TimeDelta media_time = renderer_->GetMediaTime();
  if (!media_time.is_positive()) {
    // No audio is audible yet.
    return;
  }
  RunOnStart();
  while (!words_.empty() &&
         base::Seconds(words_.front().start_sec) <= media_time) {
    const PocketTtsEngine::Word word = words_.front();
    words_.pop_front();
    on_word_.Run(word.start_char, word.end_char);
  }
}

void UtterancePlayer::OnEndOfStream() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The renderer runs this callback from its own method, so `on_end_`, which
  // can delete the renderer, runs in a new task.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&UtterancePlayer::RunOnEnd, weak_factory_.GetWeakPtr()));
}

void UtterancePlayer::RunOnEnd() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  word_timer_.Stop();
  RunOnStart();
  // All the audio played, so the words that are left are audible too.
  for (const PocketTtsEngine::Word& word : words_) {
    on_word_.Run(word.start_char, word.end_char);
  }
  words_.clear();
  if (on_end_) {
    // The callback can delete `this`.
    std::move(on_end_).Run();
  }
}

void UtterancePlayer::RunOnStart() {
  if (on_start_) {
    VLOG(1) << "UtterancePlayer: audible "
            << (base::TimeTicks::Now() - created_).InMilliseconds()
            << " ms after the player was made, media time "
            << renderer_->GetMediaTime().InMilliseconds() << " ms";
    std::move(on_start_).Run();
  }
}

}  // namespace speech_synthesis
