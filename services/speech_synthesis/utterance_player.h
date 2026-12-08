/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_SERVICES_SPEECH_SYNTHESIS_UTTERANCE_PLAYER_H_
#define BRAVE_SERVICES_SPEECH_SYNTHESIS_UTTERANCE_PLAYER_H_

#include <cstdint>
#include <memory>
#include <vector>

#include "base/containers/circular_deque.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "media/base/audio_renderer_sink.h"
#include "media/mojo/mojom/audio_stream_factory.mojom.h"
#include "mojo/public/cpp/bindings/pending_remote.h"

namespace audio {
class OutputDevice;
}  // namespace audio

namespace readaloud {
class AudioSegmentQueue;
class ReadAloudAudioRenderer;
}  // namespace readaloud

namespace speech_synthesis {

// Plays silence on its own output stream, so that the audio device keeps
// running. A new stream of an UtterancePlayer then starts at once.
class SilentAudioOutput : public media::AudioRendererSink::RenderCallback {
 public:
  explicit SilentAudioOutput(
      mojo::PendingRemote<media::mojom::AudioStreamFactory> factory);
  SilentAudioOutput(const SilentAudioOutput&) = delete;
  SilentAudioOutput& operator=(const SilentAudioOutput&) = delete;
  ~SilentAudioOutput() override;

  // media::AudioRendererSink::RenderCallback:
  int Render(base::TimeDelta delay,
             base::TimeTicks delay_timestamp,
             const media::AudioGlitchInfo& glitch_info,
             media::AudioBus* dest) override;
  void OnRenderError() override;

 private:
  std::unique_ptr<audio::OutputDevice> output_device_;
};

// Plays the audio of one utterance on its own output stream. The renderer and
// the segment queue are the ones of Chromium's Read Aloud
// (//chrome/services/readaloud). The renderer reports the end when all the
// audio played, and its media time is the time of the audio that is audible
// now. The player sends a word when the media time reaches the start of the
// word. The renderer can also report words, but only with the audio segment
// that has them, and the engine sends most word times after the audio of
// their sentence. Delete the player to cancel: the stream stops at once. All
// methods and callbacks run on the sequence that made the player.
class UtterancePlayer {
 public:
  // PocketTTS makes 24 kHz mono audio.
  static constexpr int kSampleRate = 24000;

  struct Word {
    // UTF-16 code units in the request text. `end_char` is exclusive.
    uint32_t start_char = 0;
    uint32_t end_char = 0;
    // Seconds from the start of the utterance audio.
    float start_sec = 0;
  };

  using WordCallback =
      base::RepeatingCallback<void(uint32_t start_char, uint32_t end_char)>;

  // `on_start` runs when the first audio is audible. `on_end` runs in its
  // own task, so it can delete the player.
  UtterancePlayer(mojo::PendingRemote<media::mojom::AudioStreamFactory> factory,
                  float volume,
                  base::OnceClosure on_start,
                  WordCallback on_word,
                  base::OnceClosure on_end);
  UtterancePlayer(const UtterancePlayer&) = delete;
  UtterancePlayer& operator=(const UtterancePlayer&) = delete;
  ~UtterancePlayer();

  // Queues a chunk of the engine: audio (`kSampleRate`, mono), word times,
  // or both.
  void AddChunk(std::vector<float> samples, std::vector<Word> words);
  // No chunk follows. `on_end` runs when the queued audio played.
  void MarkEnd();
  void Pause();
  void Resume();

 private:
  // Sends the words that the media time reached.
  void SendAudibleWords();
  void OnEndOfStream();
  void RunOnEnd();
  void RunOnStart();

  const base::TimeTicks created_ = base::TimeTicks::Now();
  base::OnceClosure on_start_;
  WordCallback on_word_;
  base::OnceClosure on_end_;
  // The duration of the audio queued so far: the timestamp of the next
  // chunk.
  base::TimeDelta queued_duration_;
  // The words that are not sent yet, in order of their start.
  base::circular_deque<Word> words_;
  // Runs SendAudibleWords() while the audio plays.
  base::RepeatingTimer word_timer_;

  // Destroyed in reverse order: the output stream (and its audio thread)
  // first, then the renderer that the audio thread calls, then the queue
  // that the renderer reads.
  std::unique_ptr<readaloud::AudioSegmentQueue> queue_;
  std::unique_ptr<readaloud::ReadAloudAudioRenderer> renderer_;
  std::unique_ptr<audio::OutputDevice> output_device_;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<UtterancePlayer> weak_factory_{this};
};

}  // namespace speech_synthesis

#endif  // BRAVE_SERVICES_SPEECH_SYNTHESIS_UTTERANCE_PLAYER_H_
