/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_SERVICES_SPEECH_RECOGNITION_LITERT_SPEECH_RECOGNITION_CONTEXT_H_
#define BRAVE_SERVICES_SPEECH_RECOGNITION_LITERT_SPEECH_RECOGNITION_CONTEXT_H_

#include <memory>
#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "base/time/time.h"
#include "media/mojo/mojom/speech_recognition.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace media {
class ConvertingAudioFifo;
}  // namespace media

namespace speech_recognition {

class NemotronLitertModel;
class NemotronLitertStream;

// Upstream's speech recognition context, served by the LiteRT model. The
// clients are upstream's: SodaSpeechRecognitionEngineImpl binds a recognizer
// for each Web Speech session, and BindWebSpeechRecognizer puts upstream's
// SodaSpeechRecognizerImpl (the recognition.start(track) path) in front of
// one. Results are plain media::SpeechRecognitionResult, no SODA formats.
class LitertSpeechRecognitionContext
    : public media::mojom::SpeechRecognitionContext {
 public:
  // `get_model` gives the loaded model, or null before Init.
  explicit LitertSpeechRecognitionContext(
      base::RepeatingCallback<NemotronLitertModel*()> get_model);
  LitertSpeechRecognitionContext(const LitertSpeechRecognitionContext&) =
      delete;
  LitertSpeechRecognitionContext& operator=(
      const LitertSpeechRecognitionContext&) = delete;
  ~LitertSpeechRecognitionContext() override;

  // media::mojom::SpeechRecognitionContext:
  void BindRecognizer(
      mojo::PendingReceiver<media::mojom::SpeechRecognitionRecognizer> receiver,
      mojo::PendingRemote<media::mojom::SpeechRecognitionRecognizerClient>
          client,
      media::mojom::SpeechRecognitionOptionsPtr options,
      BindRecognizerCallback callback) override;
  void BindWebSpeechRecognizer(
      mojo::PendingReceiver<media::mojom::SpeechRecognitionSession>
          session_receiver,
      mojo::PendingRemote<media::mojom::SpeechRecognitionSessionClient>
          session_client,
      mojo::PendingReceiver<media::mojom::SpeechRecognitionAudioForwarder>
          audio_forwarder,
      int channel_count,
      int sample_rate,
      media::mojom::SpeechRecognitionOptionsPtr options,
      bool continuous) override;

 private:
  // False when the model is not loaded or the stream cannot start.
  // `language` selects the prompt of a multilingual model.
  bool CreateRecognizer(
      mojo::PendingReceiver<media::mojom::SpeechRecognitionRecognizer> receiver,
      mojo::PendingRemote<media::mojom::SpeechRecognitionRecognizerClient>
          client,
      const std::optional<std::string>& language);

  base::RepeatingCallback<NemotronLitertModel*()> get_model_;
};

// One recognition for an upstream client. Audio arrives as int16 at any rate
// and channel count, and is mixed down and resampled to 16 kHz mono. Partial
// text goes to the client after each chunk that the model runs. MarkDone()
// runs the last chunk, sends the final text and then
// OnSpeechRecognitionStopped().
class LitertSpeechRecognitionRecognizer
    : public media::mojom::SpeechRecognitionRecognizer {
 public:
  LitertSpeechRecognitionRecognizer(
      std::unique_ptr<NemotronLitertStream> stream,
      mojo::PendingRemote<media::mojom::SpeechRecognitionRecognizerClient>
          client);
  LitertSpeechRecognitionRecognizer(const LitertSpeechRecognitionRecognizer&) =
      delete;
  LitertSpeechRecognitionRecognizer& operator=(
      const LitertSpeechRecognitionRecognizer&) = delete;
  ~LitertSpeechRecognitionRecognizer() override;

  // media::mojom::SpeechRecognitionRecognizer:
  void SendAudioToSpeechRecognitionService(
      media::mojom::AudioDataS16Ptr buffer,
      std::optional<base::TimeDelta> media_start_pts) override;
  void MarkDone() override;
  void OnLanguageChanged(const std::string& language) override;
  void OnMaskOffensiveWordsChanged(bool mask_offensive_words) override;
  void UpdateRecognitionContext(
      const media::SpeechRecognitionRecognitionContext& recognition_context)
      override;

 private:
  // Passes what the resampler has ready to the model. `send_partial` sends
  // the partial text when a chunk ran.
  bool DrainResampler(bool send_partial);
  void SendResult(bool is_final);
  void Fail();

  std::unique_ptr<NemotronLitertStream> stream_;
  mojo::Remote<media::mojom::SpeechRecognitionRecognizerClient> client_;
  // Set while the input is not 16 kHz mono.
  std::unique_ptr<media::ConvertingAudioFifo> resampler_;
  int input_sample_rate_ = 0;
  int input_channels_ = 0;
  bool done_ = false;
};

}  // namespace speech_recognition

#endif  // BRAVE_SERVICES_SPEECH_RECOGNITION_LITERT_SPEECH_RECOGNITION_CONTEXT_H_
