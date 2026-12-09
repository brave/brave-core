/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/services/speech_recognition/litert_speech_recognition_context.h"

#include <utility>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/numerics/checked_math.h"
#include "brave/services/speech_recognition/nemotron_litert_engine.h"
#include "chrome/services/speech/soda_speech_recognizer_impl.h"
#include "media/base/audio_bus.h"
#include "media/base/audio_parameters.h"
#include "media/base/audio_sample_types.h"
#include "media/base/channel_layout.h"
#include "media/base/converting_audio_fifo.h"
#include "media/mojo/mojom/speech_recognition_result.h"
#include "mojo/public/cpp/bindings/message.h"
#include "mojo/public/cpp/bindings/self_owned_receiver.h"

namespace speech_recognition {

namespace {

// The resampler's output buffers: 100 ms, the chunk size of upstream's Web
// Speech engine.
constexpr int kResampledFrames = kSampleRateHz / 10;

constexpr float kInt16Scale = 1.f / 32768.f;

}  // namespace

// --------------------------------------------- LitertSpeechRecognitionContext

LitertSpeechRecognitionContext::LitertSpeechRecognitionContext(
    base::RepeatingCallback<NemotronLitertModel*()> get_model)
    : get_model_(std::move(get_model)) {}

LitertSpeechRecognitionContext::~LitertSpeechRecognitionContext() = default;

void LitertSpeechRecognitionContext::BindRecognizer(
    mojo::PendingReceiver<media::mojom::SpeechRecognitionRecognizer> receiver,
    mojo::PendingRemote<media::mojom::SpeechRecognitionRecognizerClient> client,
    media::mojom::SpeechRecognitionOptionsPtr options,
    BindRecognizerCallback callback) {
  // The model takes one channel, so the client mixes down. Upstream's service
  // also answers this flag only when the recognizer is made.
  if (CreateRecognizer(std::move(receiver), std::move(client),
                       options->language)) {
    std::move(callback).Run(/*is_multichannel_supported=*/false);
  }
}

void LitertSpeechRecognitionContext::BindWebSpeechRecognizer(
    mojo::PendingReceiver<media::mojom::SpeechRecognitionSession>
        session_receiver,
    mojo::PendingRemote<media::mojom::SpeechRecognitionSessionClient>
        session_client,
    mojo::PendingReceiver<media::mojom::SpeechRecognitionAudioForwarder>
        audio_forwarder,
    int channel_count,
    int sample_rate,
    media::mojom::SpeechRecognitionOptionsPtr options,
    bool continuous) {
  // The same wiring as upstream's SpeechRecognitionServiceImpl: upstream's
  // session (endpointer and Web Speech events) in front of our recognizer.
  mojo::PendingRemote<media::mojom::SpeechRecognitionRecognizer> recognizer;
  mojo::PendingReceiver<media::mojom::SpeechRecognitionRecognizerClient>
      recognizer_client;
  if (!CreateRecognizer(recognizer.InitWithNewPipeAndPassReceiver(),
                        recognizer_client.InitWithNewPipeAndPassRemote(),
                        options->language)) {
    return;
  }
  mojo::MakeSelfOwnedReceiver(
      std::make_unique<speech::SodaSpeechRecognizerImpl>(
          continuous, sample_rate, std::move(recognizer),
          std::move(recognizer_client), std::move(session_client),
          std::move(audio_forwarder)),
      std::move(session_receiver));
}

bool LitertSpeechRecognitionContext::CreateRecognizer(
    mojo::PendingReceiver<media::mojom::SpeechRecognitionRecognizer> receiver,
    mojo::PendingRemote<media::mojom::SpeechRecognitionRecognizerClient> client,
    const std::optional<std::string>& language) {
  NemotronLitertModel* model = get_model_.Run();
  if (!model) {
    LOG(ERROR) << "NemotronLitert: recognizer requested before Init";
    return false;
  }
  // The multilingual model needs the language of the session. The browser
  // gives only languages that the model serves, so "auto" is a fallback.
  std::optional<int> prompt_id;
  if (model->prompts() > 0) {
    prompt_id = model->GetPromptId(language.value_or("auto"));
    if (!prompt_id) {
      LOG(ERROR) << "NemotronLitert: no prompt for language "
                 << language.value_or("(none)");
      return false;
    }
    VLOG(1) << "NemotronLitert: language " << language.value_or("(none)")
            << ", prompt " << *prompt_id;
  }
  std::unique_ptr<NemotronLitertStream> stream =
      NemotronLitertStream::Create(*model, prompt_id);
  if (!stream) {
    return false;
  }
  mojo::MakeSelfOwnedReceiver(
      std::make_unique<LitertSpeechRecognitionRecognizer>(std::move(stream),
                                                          std::move(client)),
      std::move(receiver));
  return true;
}

// ------------------------------------------ LitertSpeechRecognitionRecognizer

LitertSpeechRecognitionRecognizer::LitertSpeechRecognitionRecognizer(
    std::unique_ptr<NemotronLitertStream> stream,
    mojo::PendingRemote<media::mojom::SpeechRecognitionRecognizerClient> client)
    : stream_(std::move(stream)), client_(std::move(client)) {}

LitertSpeechRecognitionRecognizer::~LitertSpeechRecognitionRecognizer() =
    default;

void LitertSpeechRecognitionRecognizer::SendAudioToSpeechRecognitionService(
    media::mojom::AudioDataS16Ptr buffer,
    std::optional<base::TimeDelta> media_start_pts) {
  if (done_ || !stream_) {
    return;
  }
  size_t samples = 0;
  if (buffer->channel_count <= 0 || buffer->sample_rate <= 0 ||
      buffer->frame_count < 0 ||
      !base::CheckMul(buffer->frame_count, buffer->channel_count)
           .AssignIfValid(&samples) ||
      samples != buffer->data.size()) {
    mojo::ReportBadMessage("Invalid audio data");
    return;
  }
  if (buffer->frame_count == 0) {
    return;
  }

  std::optional<size_t> ran;
  if (buffer->sample_rate == kSampleRateHz && buffer->channel_count == 1) {
    std::vector<float> floats(buffer->data.size());
    for (size_t i = 0; i < floats.size(); ++i) {
      floats[i] = buffer->data[i] * kInt16Scale;
    }
    ran = stream_->AddAudio(floats);
  } else {
    if (!resampler_ || input_sample_rate_ != buffer->sample_rate ||
        input_channels_ != buffer->channel_count) {
      // A format change mid-stream drops what the old resampler holds, as a
      // SODA reset would.
      input_sample_rate_ = buffer->sample_rate;
      input_channels_ = buffer->channel_count;
      resampler_ = std::make_unique<media::ConvertingAudioFifo>(
          media::AudioParameters(
              media::AudioParameters::AUDIO_PCM_LOW_LATENCY,
              media::ChannelLayoutConfig::Guess(input_channels_),
              input_sample_rate_, buffer->frame_count),
          media::AudioParameters(media::AudioParameters::AUDIO_PCM_LOW_LATENCY,
                                 media::ChannelLayoutConfig::Mono(),
                                 kSampleRateHz, kResampledFrames));
    }
    auto bus = media::AudioBus::Create(input_channels_, buffer->frame_count);
    bus->FromInterleaved<media::SignedInt16SampleTypeTraits>(
        base::span<const int16_t>(buffer->data));
    resampler_->Push(std::move(bus));
    if (!DrainResampler(/*send_partial=*/true)) {
      Fail();
      return;
    }
    return;
  }
  if (!ran) {
    Fail();
    return;
  }
  if (*ran > 0) {
    SendResult(/*is_final=*/false);
  }
}

bool LitertSpeechRecognitionRecognizer::DrainResampler(bool send_partial) {
  size_t ran = 0;
  while (resampler_->HasOutput()) {
    const media::AudioBus* out = resampler_->PeekOutput();
    std::optional<size_t> chunks = stream_->AddAudio(out->channel(0));
    resampler_->PopOutput();
    if (!chunks) {
      return false;
    }
    ran += *chunks;
  }
  if (ran > 0 && send_partial) {
    SendResult(/*is_final=*/false);
  }
  return true;
}

void LitertSpeechRecognitionRecognizer::MarkDone() {
  if (done_ || !stream_) {
    return;
  }
  done_ = true;
  if (resampler_) {
    resampler_->Flush();
    // No partial result here: after MarkDone() upstream's recognizer takes
    // the next result as the last one, final or not.
    if (!DrainResampler(/*send_partial=*/false)) {
      Fail();
      return;
    }
  }
  if (!stream_->Finish()) {
    Fail();
    return;
  }
  SendResult(/*is_final=*/true);
  VLOG(1) << "NemotronLitert: recognizer done after " << stream_->chunks()
          << " chunks";
  stream_.reset();
  if (client_.is_bound()) {
    client_->OnSpeechRecognitionStopped();
  }
}

void LitertSpeechRecognitionRecognizer::OnLanguageChanged(
    const std::string& language) {
  // The language prompt is set when the recognizer is made. Upstream calls
  // this only for Live Caption.
}

void LitertSpeechRecognitionRecognizer::OnMaskOffensiveWordsChanged(
    bool mask_offensive_words) {}

void LitertSpeechRecognitionRecognizer::UpdateRecognitionContext(
    const media::SpeechRecognitionRecognitionContext& recognition_context) {}

void LitertSpeechRecognitionRecognizer::SendResult(bool is_final) {
  if (!client_.is_bound()) {
    return;
  }
  const std::string text = stream_->Transcript();
  // Upstream's clients take an empty final as no result. A partial is sent
  // only when it has text.
  if (text.empty()) {
    return;
  }
  client_->OnSpeechRecognitionRecognitionEvent(
      media::SpeechRecognitionResult(text, is_final), base::DoNothing());
}

void LitertSpeechRecognitionRecognizer::Fail() {
  done_ = true;
  stream_.reset();
  if (client_.is_bound()) {
    client_->OnSpeechRecognitionError();
  }
}

}  // namespace speech_recognition
