/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_SERVICES_SPEECH_SYNTHESIS_SPEECH_SYNTHESIS_SERVICE_H_
#define BRAVE_SERVICES_SPEECH_SYNTHESIS_SPEECH_SYNTHESIS_SERVICE_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/threading/sequence_bound.h"
#include "base/timer/timer.h"
#include "brave/components/local_ai/core/on_device_speech_synthesis.mojom.h"
#include "brave/services/speech_synthesis/pocket_tts_engine.h"
#include "brave/services/speech_synthesis/utterance_player.h"
#include "media/mojo/mojom/audio_stream_factory.mojom.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace speech_synthesis {

// Runs PocketTTS in a sandboxed utility process and plays the audio. The mojo
// calls and the playback run on the main thread. The engine runs on its own
// sequence, so that a long synthesis does not block the cancellation of an
// utterance.
class SpeechSynthesisService : public local_ai::mojom::SpeechSynthesisService,
                               public local_ai::mojom::TtsPlayback {
 public:
  explicit SpeechSynthesisService(
      mojo::PendingReceiver<local_ai::mojom::SpeechSynthesisService> receiver);
  SpeechSynthesisService(const SpeechSynthesisService&) = delete;
  SpeechSynthesisService& operator=(const SpeechSynthesisService&) = delete;
  ~SpeechSynthesisService() override;

  // local_ai::mojom::SpeechSynthesisService:
  void LoadModel(local_ai::mojom::PocketTtsModelFilesPtr files,
                 uint32_t num_threads,
                 uint32_t decoder_threads,
                 LoadModelCallback callback) override;
  void KeepAudioOutputOpen(
      mojo::PendingRemote<media::mojom::AudioStreamFactory> factory) override;
  void Synthesize(
      const std::string& text,
      const std::string& voice_id,
      float volume,
      mojo::PendingRemote<media::mojom::AudioStreamFactory> factory,
      mojo::PendingReceiver<local_ai::mojom::TtsPlayback> playback,
      mojo::PendingRemote<local_ai::mojom::TtsPlaybackClient> client,
      SynthesizeCallback callback) override;

  // local_ai::mojom::TtsPlayback, for the job of the current receiver:
  void Pause() override;
  void Resume() override;

 private:
  using CancelFlag = PocketTtsEngine::CancelFlag;

  // Owns the engine on the engine sequence.
  class EngineHost {
   public:
    EngineHost();
    ~EngineHost();
    std::optional<std::vector<std::string>> Load(PocketTtsFiles files,
                                                 int num_threads,
                                                 int decoder_threads);
    void Synthesize(const std::u16string& text,
                    const std::string& voice_id,
                    scoped_refptr<CancelFlag> cancelled,
                    PocketTtsEngine::ChunkCallback on_chunk,
                    PocketTtsEngine::DoneCallback on_done);

   private:
    std::unique_ptr<PocketTtsEngine> engine_;
  };

  // One utterance: its synthesis and its playback.
  struct Job {
    Job();
    ~Job();
    mojo::Remote<local_ai::mojom::TtsPlaybackClient> client;
    mojo::ReceiverId playback_id;
    std::unique_ptr<UtterancePlayer> player;
    scoped_refptr<CancelFlag> cancelled;
    // The reply of Synthesize().
    SynthesizeCallback done;
  };

  void OnModelLoaded(LoadModelCallback callback,
                     std::optional<std::vector<std::string>> voice_ids);
  void OnChunk(int job_id, PocketTtsEngine::Chunk chunk);
  void OnSynthesisDone(int job_id, bool success);
  void OnPlaybackStarted(int job_id);
  void OnPlaybackWord(int job_id, uint32_t start_char, uint32_t end_char);
  void OnPlaybackEnded(int job_id);
  // The browser closed a pipe of the job: cancels it.
  void OnPlaybackDisconnected();
  void CancelJob(int job_id);
  // Deletes the job, which stops its audio, and replies to Synthesize().
  void FinishJob(int job_id);
  Job* FindJob(int job_id);
  // Closes the silent output 10 s after the last job.
  void MaybeScheduleSilentOutputClose();
  void CloseSilentOutput();

  mojo::Receiver<local_ai::mojom::SpeechSynthesisService> receiver_;
  // The context of each receiver is its job ID.
  mojo::ReceiverSet<local_ai::mojom::TtsPlayback, int> playback_receivers_;
  base::SequenceBound<EngineHost> engine_host_;
  int next_job_id_ = 0;
  base::flat_map<int, std::unique_ptr<Job>> jobs_;
  // Keeps the audio device running while the service has work.
  std::unique_ptr<SilentAudioOutput> silent_output_;
  base::OneShotTimer silent_output_timer_;
  base::WeakPtrFactory<SpeechSynthesisService> weak_factory_{this};
};

}  // namespace speech_synthesis

#endif  // BRAVE_SERVICES_SPEECH_SYNTHESIS_SPEECH_SYNTHESIS_SERVICE_H_
