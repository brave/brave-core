/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/services/speech_synthesis/pocket_tts_engine.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
#include <optional>
#include <string_view>
#include <utility>

#include "base/compiler_specific.h"
#include "base/containers/span.h"
#include "base/logging.h"
#include "base/memory/ptr_util.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "base/numerics/byte_conversions.h"
#include "base/numerics/safe_conversions.h"
#include "base/rand_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/elapsed_timer.h"
#include "brave/services/speech_synthesis/pocket_tts_text.h"
#include "brave/services/speech_synthesis/pocket_tts_tokenizer.h"
#include "third_party/tflite/src/tensorflow/lite/core/c/common.h"
#include "third_party/tflite/src/tensorflow/lite/core/interpreter.h"
#include "third_party/tflite/src/tensorflow/lite/core/interpreter_builder.h"
#include "third_party/tflite/src/tensorflow/lite/core/kernels/register.h"
#include "third_party/tflite/src/tensorflow/lite/core/model_builder.h"
#include "third_party/tflite/src/tensorflow/lite/core/subgraph.h"
#include "third_party/tflite/src/tensorflow/lite/signature_runner.h"

namespace speech_synthesis {

namespace {

// Shapes of the PocketTTS export (PocketTtsSynthesizer.kt).
constexpr int kWidth = 1024;  // flow-LM width
constexpr int kHeadDim = 64;
constexpr int kHeads = 16;
constexpr int kLayers = 6;
constexpr int kGroups = kLayers * kHeads;  // packed KV groups
constexpr int kKvCapacity = 512;           // voice + text + audio frames
constexpr int kLatentDim = 32;
constexpr double kRopeTheta = 10000.0;

constexpr int kSamplesPerFrame = 1920;
// The streaming Mimi graph: decoder positions for each frame.
constexpr int kStreamPositionsPerFrame = 16;

constexpr float kTemperature = 0.3f;
constexpr float kEosThreshold = -4.0f;
// pocket-tts ignores the EOS logit in the first frames of a chunk.
constexpr int kMinFramesBeforeEos = 6;
// 5 ms at 24 kHz.
constexpr size_t kFadeInSamples = 120;
constexpr size_t kMaxTokensPerChunk = 50;
constexpr double kTokensPerSecond = 3.0;
constexpr double kGenerationPaddingSeconds = 2.0;
constexpr double kFrameRate = 12.5;
constexpr float kMaskNegative = -1e4f;
// Text tokens for each call of the prefill graph.
constexpr int kPrefillTokens = 64;

// eos | latent | new K [96][64] | new V [96][64]
constexpr int kStepOutputSize = 1 + kLatentDim + 2 * kGroups * kHeadDim;

float HalfToFloat(uint16_t h) {
  const uint32_t sign = static_cast<uint32_t>(h & 0x8000) << 16;
  uint32_t exponent = (h >> 10) & 0x1f;
  uint32_t mantissa = h & 0x3ff;
  uint32_t bits;
  if (exponent == 0) {
    if (mantissa == 0) {
      bits = sign;
    } else {
      // Subnormal: normalize.
      exponent = 127 - 15 + 1;
      while (!(mantissa & 0x400)) {
        mantissa <<= 1;
        --exponent;
      }
      mantissa &= 0x3ff;
      bits = sign | (exponent << 23) | (mantissa << 13);
    }
  } else if (exponent == 31) {
    bits = sign | 0x7f800000 | (mantissa << 13);
  } else {
    bits = sign | ((exponent + 127 - 15) << 23) | (mantissa << 13);
  }
  return std::bit_cast<float>(bits);
}

uint16_t ReadU16(base::span<const uint8_t> bytes, size_t index) {
  return static_cast<uint16_t>(bytes[2 * index] | (bytes[2 * index + 1] << 8));
}

std::optional<std::vector<float>> ReadFloats(base::File& file,
                                             size_t expected_count) {
  base::MemoryMappedFile mapped;
  if (!mapped.Initialize(std::move(file)) ||
      mapped.length() != expected_count * sizeof(float)) {
    return std::nullopt;
  }
  std::vector<float> out(expected_count);
  base::as_writable_byte_span(base::allow_nonunique_obj, out)
      .copy_from(mapped.bytes());
  return out;
}

// A standard normal value (Box-Muller).
float Gaussian() {
  const double u1 = std::max(base::RandDouble(), 1e-12);
  const double u2 = base::RandDouble();
  return static_cast<float>(std::sqrt(-2.0 * std::log(u1)) *
                            std::cos(2.0 * std::numbers::pi * u2));
}

// Fades in the first 5 ms of an utterance, as pocket-tts does: a new Mimi
// decoder state starts with a small step, which sounds like a click.
// `faded` counts the samples of the utterance that went through here.
void FadeIn(std::vector<float>& samples, size_t& faded) {
  for (size_t i = 0; i < samples.size() && faded < kFadeInSamples;
       ++i, ++faded) {
    samples[i] *= static_cast<float>(faded) / (kFadeInSamples - 1);
  }
}

}  // namespace

// A TFLite model file and its interpreter, with XNNPACK. The graphs of one
// file (its signatures) share it, and so its weights.
class PocketTtsModel : public base::RefCounted<PocketTtsModel> {
 public:
  static scoped_refptr<PocketTtsModel> Create(base::File file,
                                              int num_threads) {
    auto model = base::WrapRefCounted(new PocketTtsModel());
    if (!model->mapped_.Initialize(std::move(file))) {
      return nullptr;
    }
    model->model_ = tflite::FlatBufferModel::VerifyAndBuildFromBuffer(
        reinterpret_cast<const char*>(model->mapped_.data()),
        model->mapped_.length());
    if (!model->model_) {
      LOG(ERROR) << "PocketTTS: invalid TFLite model";
      return nullptr;
    }
    tflite::InterpreterBuilder builder(*model->model_, model->resolver_);
    builder.SetNumThreads(num_threads);
    if (builder(&model->interpreter_) != kTfLiteOk || !model->interpreter_) {
      LOG(ERROR) << "PocketTTS: cannot build the interpreter";
      return nullptr;
    }
    return model;
  }

  tflite::Interpreter& interpreter() { return *interpreter_; }

 private:
  friend class base::RefCounted<PocketTtsModel>;

  PocketTtsModel() = default;
  ~PocketTtsModel() = default;

  // Declared in this order: the interpreter uses the resolver's
  // registrations and the model, and the model uses the mapping.
  base::MemoryMappedFile mapped_;
  std::unique_ptr<tflite::FlatBufferModel> model_;
  tflite::ops::builtin::BuiltinOpResolver resolver_;
  std::unique_ptr<tflite::Interpreter> interpreter_;
};

namespace {

// "serving_default_args_3:0" or "args_3" -> 3.
std::optional<size_t> ArgIndex(std::string_view name) {
  const size_t at = name.rfind("args_");
  if (at == std::string_view::npos) {
    return std::nullopt;
  }
  std::string_view number = name.substr(at + 5);
  number = number.substr(0, number.find(':'));
  size_t index = 0;
  if (!base::StringToSizeT(number, &index)) {
    return std::nullopt;
  }
  return index;
}

}  // namespace

// One signature of a PocketTtsModel. Inputs are in the order of the
// export's args_0, args_1, ... names. There is one output.
class PocketTtsGraph {
 public:
  // The signature `key` of `model`.
  static std::unique_ptr<PocketTtsGraph> Create(
      scoped_refptr<PocketTtsModel> model,
      const std::string& key,
      const std::vector<size_t>& input_sizes,
      size_t output_size) {
    auto graph = base::WrapUnique(new PocketTtsGraph());
    tflite::Interpreter& interpreter = model->interpreter();
    // Input name and tensor index, in the subgraph of the graph.
    std::vector<std::pair<std::string, int>> inputs;
    graph->runner_ = interpreter.GetSignatureRunner(key.c_str());
    const int subgraph = interpreter.GetSubgraphIndexFromSignature(key.c_str());
    if (!graph->runner_ || subgraph < 0 ||
        graph->runner_->AllocateTensors() != kTfLiteOk ||
        interpreter.signature_outputs(key.c_str()).size() != 1) {
      LOG(ERROR) << "PocketTTS: no signature " << key;
      return nullptr;
    }
    graph->subgraph_ = interpreter.subgraph(subgraph);
    for (const auto& [name, tensor] :
         interpreter.signature_inputs(key.c_str())) {
      inputs.emplace_back(name, static_cast<int>(tensor));
    }
    const int output = static_cast<int>(
        interpreter.signature_outputs(key.c_str()).begin()->second);
    if (inputs.size() != input_sizes.size()) {
      return nullptr;
    }
    graph->inputs_.assign(input_sizes.size(), -1);
    for (const auto& [name, tensor] : inputs) {
      const std::optional<size_t> index = ArgIndex(name);
      if (!index || *index >= input_sizes.size()) {
        return nullptr;
      }
      graph->inputs_[*index] = tensor;
    }
    for (size_t i = 0; i < input_sizes.size(); ++i) {
      const TfLiteTensor* tensor =
          graph->inputs_[i] < 0 ? nullptr
                                : graph->subgraph_->tensor(graph->inputs_[i]);
      if (!tensor || tensor->type != kTfLiteFloat32 ||
          tensor->bytes != input_sizes[i] * sizeof(float)) {
        LOG(ERROR) << "PocketTTS: unexpected input " << i;
        return nullptr;
      }
    }
    graph->output_ = output;
    const TfLiteTensor* out = graph->subgraph_->tensor(output);
    if (!out || out->type != kTfLiteFloat32 ||
        out->bytes != output_size * sizeof(float)) {
      LOG(ERROR) << "PocketTTS: unexpected output";
      return nullptr;
    }
    graph->model_ = std::move(model);
    return graph;
  }

  base::span<float> input(size_t index) {
    TfLiteTensor* tensor = subgraph_->tensor(inputs_[index]);
    // SAFETY: AllocateTensors() sized the tensor to `bytes`.
    return UNSAFE_BUFFERS(
        base::span<float>(reinterpret_cast<float*>(tensor->data.raw),
                          tensor->bytes / sizeof(float)));
  }

  base::span<const float> output() const {
    const TfLiteTensor* tensor = subgraph_->tensor(output_);
    // SAFETY: AllocateTensors() sized the tensor to `bytes`.
    return UNSAFE_BUFFERS(base::span<const float>(
        reinterpret_cast<const float*>(tensor->data.raw),
        tensor->bytes / sizeof(float)));
  }

  bool Invoke() { return runner_->Invoke() == kTfLiteOk; }

  // Makes input `index` use the memory of input `other_index` of `other`,
  // which must outlive this graph. The two graphs then see the same values.
  bool ShareInput(size_t index, PocketTtsGraph& other, size_t other_index) {
    TfLiteTensor* source = other.subgraph_->tensor(other.inputs_[other_index]);
    TfLiteTensor* tensor = subgraph_->tensor(inputs_[index]);
    if (source->bytes != tensor->bytes) {
      return false;
    }
    const TfLiteCustomAllocation allocation{source->data.raw, source->bytes};
    if (subgraph_->SetCustomAllocationForTensor(inputs_[index], allocation) !=
        kTfLiteOk) {
      return false;
    }
    return runner_->AllocateTensors() == kTfLiteOk;
  }

 private:
  PocketTtsGraph() = default;

  scoped_refptr<PocketTtsModel> model_;
  // Owned by the interpreter of `model_`.
  raw_ptr<tflite::Subgraph> subgraph_ = nullptr;
  // Null for the main subgraph.
  raw_ptr<tflite::SignatureRunner> runner_ = nullptr;
  // Tensor indices in `subgraph_`.
  std::vector<int> inputs_;
  int output_ = -1;
};

// The streaming Mimi decoder: decode_1, decode_2 and decode_4 take that many
// latents and the decoder state, and give the audio and the next state. The
// state goes on from one call to the next, also over sentences. Its size
// comes from the graph.
class PocketTtsStreamingDecoder {
 public:
  static std::unique_ptr<PocketTtsStreamingDecoder> Create(base::File file,
                                                           int num_threads) {
    auto decoder = base::WrapUnique(new PocketTtsStreamingDecoder());
    if (!decoder->mapped_.Initialize(std::move(file))) {
      return nullptr;
    }
    decoder->model_ = tflite::FlatBufferModel::VerifyAndBuildFromBuffer(
        reinterpret_cast<const char*>(decoder->mapped_.data()),
        decoder->mapped_.length());
    if (!decoder->model_) {
      return nullptr;
    }
    tflite::InterpreterBuilder builder(*decoder->model_, decoder->resolver_);
    builder.SetNumThreads(num_threads);
    if (builder(&decoder->interpreter_) != kTfLiteOk ||
        !decoder->interpreter_) {
      return nullptr;
    }
    for (size_t frames : {1u, 2u, 4u}) {
      const std::string key = "decode_" + base::NumberToString(frames);
      tflite::SignatureRunner* runner =
          decoder->interpreter_->GetSignatureRunner(key.c_str());
      if (!runner || runner->AllocateTensors() != kTfLiteOk) {
        LOG(ERROR) << "PocketTTS: the streaming decoder has no " << key;
        return nullptr;
      }
      // A shared decoder takes denormalized latents. The decoders of one
      // language did the denormalization in the graph.
      if (frames == 1) {
        decoder->input_name_ = runner->input_tensor("denormalized_latents")
                                   ? "denormalized_latents"
                                   : "latents";
      }
      const TfLiteTensor* latents =
          runner->input_tensor(decoder->input_name_.c_str());
      const TfLiteTensor* position = runner->input_tensor("position");
      const TfLiteTensor* state = runner->input_tensor("state");
      const TfLiteTensor* audio = runner->output_tensor("audio");
      const TfLiteTensor* next_state = runner->output_tensor("next_state");
      if (!latents || !position || !state || !audio || !next_state) {
        LOG(ERROR) << "PocketTTS: missing tensors in " << key;
        return nullptr;
      }
      if (decoder->state_size_ == 0) {
        decoder->state_size_ = state->bytes / sizeof(float);
      }
      if (latents->bytes != frames * kLatentDim * sizeof(float) ||
          position->bytes != sizeof(float) || decoder->state_size_ == 0 ||
          state->bytes != decoder->state_size_ * sizeof(float) ||
          audio->bytes != frames * kSamplesPerFrame * sizeof(float) ||
          next_state->bytes != state->bytes) {
        LOG(ERROR) << "PocketTTS: unexpected tensors in " << key;
        return nullptr;
      }
      decoder->runners_[frames] = runner;
    }
    decoder->Reset();
    return decoder;
  }

  void Reset() {
    state_.assign(state_size_, 0.0f);
    frames_decoded_ = 0;
  }

  // True when the graph takes latent x emb_std + emb_mean.
  bool takes_denormalized_latents() const {
    return input_name_ == "denormalized_latents";
  }

  // Decodes 1, 2 or 4 latents and appends their audio.
  bool Decode(base::span<const PocketTtsLatent> latents,
              std::vector<float>& audio) {
    const auto it = runners_.find(latents.size());
    if (it == runners_.end()) {
      return false;
    }
    tflite::SignatureRunner& runner = *it->second;
    base::span<float> latents_in =
        Floats(runner.input_tensor(input_name_.c_str()));
    for (size_t f = 0; f < latents.size(); ++f) {
      latents_in.subspan(f * kLatentDim, static_cast<size_t>(kLatentDim))
          .copy_from(latents[f]);
    }
    Floats(runner.input_tensor("position"))[0] =
        static_cast<float>(frames_decoded_ * kStreamPositionsPerFrame);
    Floats(runner.input_tensor("state")).copy_from(state_);
    if (runner.Invoke() != kTfLiteOk) {
      return false;
    }
    base::span(state_).copy_from(
        ConstFloats(runner.output_tensor("next_state")));
    base::span<const float> out = ConstFloats(runner.output_tensor("audio"));
    for (float sample : out) {
      audio.push_back(std::clamp(sample, -1.0f, 1.0f));
    }
    frames_decoded_ += latents.size();
    return true;
  }

 private:
  PocketTtsStreamingDecoder() = default;

  static base::span<float> Floats(TfLiteTensor* tensor) {
    // SAFETY: AllocateTensors() sized the tensor to `bytes`.
    return UNSAFE_BUFFERS(
        base::span<float>(reinterpret_cast<float*>(tensor->data.raw),
                          tensor->bytes / sizeof(float)));
  }
  static base::span<const float> ConstFloats(const TfLiteTensor* tensor) {
    // SAFETY: AllocateTensors() sized the tensor to `bytes`.
    return UNSAFE_BUFFERS(base::span<const float>(
        reinterpret_cast<const float*>(tensor->data.raw),
        tensor->bytes / sizeof(float)));
  }

  // Declared in this order: the interpreter uses the resolver and the model,
  // and the model uses the mapping.
  base::MemoryMappedFile mapped_;
  std::unique_ptr<tflite::FlatBufferModel> model_;
  tflite::ops::builtin::BuiltinOpResolver resolver_;
  std::unique_ptr<tflite::Interpreter> interpreter_;
  // Owned by `interpreter_`.
  base::flat_map<size_t, raw_ptr<tflite::SignatureRunner>> runners_;
  size_t state_size_ = 0;
  std::string input_name_;
  std::vector<float> state_;
  int frames_decoded_ = 0;
};

// The streaming decoder on its own sequence, so that it runs in parallel
// with the LM. The engine posts the latents of each piece in order. Thus the
// audio, the words and the end of an utterance reach the callbacks in order.
class PocketTtsEngine::DecodeHost {
 public:
  explicit DecodeHost(std::unique_ptr<PocketTtsStreamingDecoder> decoder)
      : decoder_(std::move(decoder)) {}
  DecodeHost(const DecodeHost&) = delete;
  DecodeHost& operator=(const DecodeHost&) = delete;
  ~DecodeHost() = default;

  // A new utterance: a zero decoder state. `start` is when the engine got
  // the utterance.
  void Start(base::TimeTicks start) {
    decoder_->Reset();
    start_ = start;
    faded_samples_ = 0;
    frames_ = 0;
    decode_time_ = base::TimeDelta();
    first_audio_.reset();
    failed_ = false;
  }

  // Decodes 1, 2 or 4 latents and sends their audio with `words`.
  void Decode(std::vector<Latent> latents,
              std::vector<Word> words,
              scoped_refptr<CancelFlag> cancelled,
              ChunkCallback on_chunk) {
    if (failed_ || cancelled->data.IsSet()) {
      return;
    }
    base::ElapsedTimer timer;
    Chunk piece;
    if (!decoder_->Decode(latents, piece.samples)) {
      failed_ = true;
      return;
    }
    decode_time_ += timer.Elapsed();
    frames_ += latents.size();
    FadeIn(piece.samples, faded_samples_);
    if (!first_audio_) {
      first_audio_ = base::TimeTicks::Now() - start_;
    }
    piece.words = std::move(words);
    on_chunk.Run(std::move(piece));
  }

  // Sends word times without audio.
  void SendWords(std::vector<Word> words,
                 scoped_refptr<CancelFlag> cancelled,
                 ChunkCallback on_chunk) {
    if (failed_ || cancelled->data.IsSet()) {
      return;
    }
    Chunk chunk;
    chunk.words = std::move(words);
    on_chunk.Run(std::move(chunk));
  }

  // The end of the utterance, after all its pieces.
  void Finish(bool success, DoneCallback on_done) {
    VLOG(1) << "PocketTTS: utterance of " << frames_ << " frames: decode "
            << decode_time_.InMilliseconds() << " ms, first audio "
            << (first_audio_ ? first_audio_->InMilliseconds() : -1)
            << " ms, done after "
            << (base::TimeTicks::Now() - start_).InMilliseconds() << " ms";
    std::move(on_done).Run(success && !failed_);
  }

 private:
  std::unique_ptr<PocketTtsStreamingDecoder> decoder_;
  base::TimeTicks start_;
  size_t faded_samples_ = 0;
  size_t frames_ = 0;
  base::TimeDelta decode_time_;
  std::optional<base::TimeDelta> first_audio_;
  bool failed_ = false;
};

PocketTtsFiles::PocketTtsFiles() = default;
PocketTtsFiles::PocketTtsFiles(PocketTtsFiles&&) = default;
PocketTtsFiles& PocketTtsFiles::operator=(PocketTtsFiles&&) = default;
PocketTtsFiles::~PocketTtsFiles() = default;

PocketTtsEngine::Chunk::Chunk() = default;
PocketTtsEngine::Chunk::Chunk(Chunk&&) = default;
PocketTtsEngine::Chunk& PocketTtsEngine::Chunk::operator=(Chunk&&) = default;
PocketTtsEngine::Chunk::~Chunk() = default;

PocketTtsEngine::Voice::Voice() = default;
PocketTtsEngine::Voice::Voice(Voice&&) = default;
PocketTtsEngine::Voice& PocketTtsEngine::Voice::operator=(Voice&&) = default;
PocketTtsEngine::Voice::~Voice() = default;

PocketTtsEngine::PocketTtsEngine() = default;
PocketTtsEngine::~PocketTtsEngine() = default;

// static
std::unique_ptr<PocketTtsEngine> PocketTtsEngine::Create(PocketTtsFiles files,
                                                         int num_threads,
                                                         int decoder_threads) {
  auto engine = base::WrapUnique(new PocketTtsEngine());
  if (!engine->Init(std::move(files), num_threads, decoder_threads)) {
    return nullptr;
  }
  return engine;
}

template <typename Method, typename... Args>
void PocketTtsEngine::RunOnDecoder(Method method, Args&&... args) {
  if (inline_decode_host_) {
    (inline_decode_host_.get()->*method)(std::forward<Args>(args)...);
    return;
  }
  decode_host_.AsyncCall(method).WithArgs(std::forward<Args>(args)...);
}

bool PocketTtsEngine::Init(PocketTtsFiles files,
                           int num_threads,
                           int decoder_threads) {
  num_threads_ = num_threads;
  if (!InitDecoder(files, decoder_threads)) {
    return false;
  }
  VLOG(1) << "PocketTTS: " << (decode_host_.is_null() ? "serial" : "parallel")
          << " decoder, " << decoder_threads << " decoder threads";
  return LoadLanguage(std::move(files));
}

bool PocketTtsEngine::InitDecoder(PocketTtsFiles& files, int decoder_threads) {
  auto streaming_decoder = PocketTtsStreamingDecoder::Create(
      std::move(files.streaming_decoder),
      decoder_threads > 0 ? decoder_threads : num_threads_);
  if (!streaming_decoder) {
    return false;
  }
  if (!streaming_decoder->takes_denormalized_latents()) {
    // The shared decoder of all languages (core/mimi_stream.tflite). The
    // language gives the latent statistics.
    LOG(ERROR) << "PocketTTS: the decoder must take denormalized latents";
    return false;
  }
  if (decoder_threads > 0) {
    decode_host_ = base::SequenceBound<DecodeHost>(
        base::ThreadPool::CreateSequencedTaskRunner(
            {base::MayBlock(), base::TaskPriority::USER_BLOCKING}),
        std::move(streaming_decoder));
  } else {
    inline_decode_host_ =
        std::make_unique<DecodeHost>(std::move(streaming_decoder));
  }
  return true;
}

bool PocketTtsEngine::LoadLanguage(PocketTtsFiles files) {
  base::ElapsedTimer timer;
  // The prefill graph uses the KV cache memory of the step graph: release it
  // first.
  prefill_.reset();
  flow_lm_.reset();
  voices_.clear();
  tokenizer_.reset();

  // x, cos, sin, the mask, K, V, noise -> eos | latent | new K | new V.
  const std::vector<size_t> step_inputs = {kWidth,
                                           kHeadDim,
                                           kHeadDim,
                                           kHeads * (kKvCapacity + 1),
                                           kGroups * kKvCapacity * kHeadDim,
                                           kGroups * kKvCapacity * kHeadDim,
                                           kLatentDim};
  // x, cos, sin, the cache mask, K, V -> new K and V of the tokens.
  const std::vector<size_t> prefill_inputs = {
      kPrefillTokens * kWidth,          kPrefillTokens * kHeadDim,
      kPrefillTokens * kHeadDim,        kKvCapacity,
      kGroups * kKvCapacity * kHeadDim, kGroups * kKvCapacity * kHeadDim};
  const size_t prefill_output = 2 * kGroups * kPrefillTokens * kHeadDim;

  scoped_refptr<PocketTtsModel> lm =
      PocketTtsModel::Create(std::move(files.flow_lm), num_threads_);
  if (!lm) {
    return false;
  }
  // One file with the signatures "step" and "prefill", which share the
  // weights.
  flow_lm_ = PocketTtsGraph::Create(lm, "step", step_inputs, kStepOutputSize);
  if (!flow_lm_) {
    return false;
  }
  prefill_ =
      PocketTtsGraph::Create(lm, "prefill", prefill_inputs, prefill_output);
  // The prefill graph reads the KV cache of the step graph: no copy, and no
  // second 25 MB cache.
  if (!prefill_ || !prefill_->ShareInput(4, *flow_lm_, 4) ||
      !prefill_->ShareInput(5, *flow_lm_, 5)) {
    LOG(ERROR) << "PocketTTS: cannot use the prefill graph";
    flow_lm_.reset();
    prefill_.reset();
    return false;
  }

  {
    base::MemoryMappedFile tokenizer_file;
    if (!tokenizer_file.Initialize(std::move(files.tokenizer))) {
      flow_lm_.reset();
      return false;
    }
    tokenizer_ = PocketTtsTokenizer::Create(
        std::string_view(reinterpret_cast<const char*>(tokenizer_file.data()),
                         tokenizer_file.length()));
    if (!tokenizer_) {
      LOG(ERROR) << "PocketTTS: invalid tokenizer";
      flow_lm_.reset();
      return false;
    }
  }

  token_embeddings_ = std::make_unique<base::MemoryMappedFile>();
  if (!token_embeddings_->Initialize(std::move(files.token_embeddings)) ||
      token_embeddings_->length() % (kWidth * 2) != 0) {
    flow_lm_.reset();
    return false;
  }
  vocab_size_ = token_embeddings_->length() / (kWidth * 2);

  auto input_projection =
      ReadFloats(files.input_projection, kWidth * kLatentDim);
  auto bos_input = ReadFloats(files.bos_input, kWidth);
  if (!input_projection || !bos_input) {
    flow_lm_.reset();
    return false;
  }
  input_projection_ = std::move(*input_projection);
  bos_input_ = std::move(*bos_input);
  // The shared decoder takes latent x std + mean.
  auto emb_std = ReadFloats(files.emb_std, kLatentDim);
  auto emb_mean = ReadFloats(files.emb_mean, kLatentDim);
  if (!emb_std || !emb_mean) {
    flow_lm_.reset();
    return false;
  }
  emb_std_ = std::move(*emb_std);
  emb_mean_ = std::move(*emb_mean);
  text_rules_ = files.text_rules;

  // pt_voice_<id>.bin: int32 T, then K and V as fp16 [96][T][64].
  for (auto& [voice_id, file] : files.voices) {
    auto mapped = std::make_unique<base::MemoryMappedFile>();
    if (!mapped->Initialize(std::move(file)) || mapped->length() < 4) {
      voices_.clear();
      flow_lm_.reset();
      return false;
    }
    base::span<const uint8_t> bytes = mapped->bytes();
    const int32_t length = base::I32FromLittleEndian(bytes.first<4u>());
    if (length <= 0 || length >= kKvCapacity / 2 ||
        bytes.size() !=
            4 + 2 * 2 * static_cast<size_t>(kGroups) * length * kHeadDim) {
      LOG(ERROR) << "PocketTTS: invalid voice " << voice_id;
      voices_.clear();
      flow_lm_.reset();
      return false;
    }
    Voice voice;
    voice.length = length;
    voice.file = std::move(mapped);
    voices_.emplace(voice_id, std::move(voice));
  }
  if (voices_.empty()) {
    flow_lm_.reset();
    return false;
  }
  VLOG(1) << "PocketTTS: language loaded in "
          << timer.Elapsed().InMilliseconds() << " ms, " << num_threads_
          << " threads, " << voices_.size() << " voices";
  return true;
}

std::vector<std::string> PocketTtsEngine::GetVoiceIds() const {
  std::vector<std::string> ids;
  for (const auto& [id, voice] : voices_) {
    ids.push_back(id);
  }
  return ids;
}

std::vector<float> PocketTtsEngine::EmbeddingRow(int token_id) const {
  std::vector<float> row(kWidth);
  base::span<const uint8_t> bytes = token_embeddings_->bytes().subspan(
      static_cast<size_t>(token_id) * kWidth * 2,
      static_cast<size_t>(kWidth) * 2);
  for (int i = 0; i < kWidth; ++i) {
    row[i] = HalfToFloat(ReadU16(bytes, i));
  }
  return row;
}

void PocketTtsEngine::ResetToVoice(const Voice& voice) {
  base::span<float> keys = flow_lm_->input(4);
  base::span<float> values = flow_lm_->input(5);
  std::ranges::fill(keys, 0.0f);
  std::ranges::fill(values, 0.0f);
  const size_t row = static_cast<size_t>(voice.length) * kHeadDim;
  const size_t count = kGroups * row;
  base::span<const uint8_t> data = voice.file->bytes().subspan(4u);
  for (int g = 0; g < kGroups; ++g) {
    const size_t dst = static_cast<size_t>(g) * kKvCapacity * kHeadDim;
    for (size_t i = 0; i < row; ++i) {
      keys[dst + i] = HalfToFloat(ReadU16(data, g * row + i));
      values[dst + i] = HalfToFloat(ReadU16(data, count + g * row + i));
    }
  }
  // The mask is [16][513]: the cache positions, then the current token.
  base::span<float> mask = flow_lm_->input(3);
  std::ranges::fill(mask, kMaskNegative);
  for (int h = 0; h < kHeads; ++h) {
    const size_t base_index = static_cast<size_t>(h) * (kKvCapacity + 1);
    for (int p = 0; p < voice.length; ++p) {
      mask[base_index + p] = 0.0f;
    }
    mask[base_index + kKvCapacity] = 0.0f;
  }
  pos_ = voice.length;
}

bool PocketTtsEngine::Prefill(const std::vector<int>& token_ids) {
  for (int id : token_ids) {
    if (id < 0 || static_cast<size_t>(id) >= vocab_size_) {
      return false;
    }
  }
  base::span<float> keys = flow_lm_->input(4);
  base::span<float> values = flow_lm_->input(5);
  base::span<float> mask = flow_lm_->input(3);
  for (size_t done = 0; done < token_ids.size();) {
    const int count = static_cast<int>(
        std::min(token_ids.size() - done, static_cast<size_t>(kPrefillTokens)));
    if (pos_ + count > kKvCapacity) {
      return false;
    }
    // Token embeddings, zero after the last token. The causal mask keeps the
    // padding out of the real tokens.
    base::span<float> x = prefill_->input(0);
    std::ranges::fill(x, 0.0f);
    for (int t = 0; t < count; ++t) {
      x.subspan(static_cast<size_t>(t) * kWidth, static_cast<size_t>(kWidth))
          .copy_from(EmbeddingRow(token_ids[done + t]));
    }
    base::span<float> cos = prefill_->input(1);
    base::span<float> sin = prefill_->input(2);
    for (int t = 0; t < kPrefillTokens; ++t) {
      for (int j = 0; j < kHeadDim / 2; ++j) {
        const double angle =
            (pos_ + t) /
            std::pow(kRopeTheta, j / static_cast<double>(kHeadDim / 2));
        const size_t at = static_cast<size_t>(t) * kHeadDim + j;
        cos[at] = cos[at + kHeadDim / 2] = static_cast<float>(std::cos(angle));
        sin[at] = sin[at + kHeadDim / 2] = static_cast<float>(std::sin(angle));
      }
    }
    base::span<float> cache_mask = prefill_->input(3);
    for (int p = 0; p < kKvCapacity; ++p) {
      cache_mask[p] = p < pos_ ? 0.0f : kMaskNegative;
    }
    // The cache inputs are the step graph's cache (ShareInput). The rows
    // after `pos_` are masked. They are never NaN: ResetToVoice() clears them.
    if (!prefill_->Invoke()) {
      return false;
    }
    // Output: K [96][64 tokens][64], then V. Append the real tokens.
    base::span<const float> out = prefill_->output();
    const size_t row = static_cast<size_t>(count) * kHeadDim;
    const size_t group_out = static_cast<size_t>(kPrefillTokens) * kHeadDim;
    const size_t values_out = static_cast<size_t>(kGroups) * group_out;
    for (int g = 0; g < kGroups; ++g) {
      const size_t dst =
          (static_cast<size_t>(g) * kKvCapacity + pos_) * kHeadDim;
      keys.subspan(dst, row).copy_from(out.subspan(g * group_out, row));
      values.subspan(dst, row).copy_from(
          out.subspan(values_out + g * group_out, row));
    }
    for (int h = 0; h < kHeads; ++h) {
      for (int t = 0; t < count; ++t) {
        mask[static_cast<size_t>(h) * (kKvCapacity + 1) + pos_ + t] = 0.0f;
      }
    }
    pos_ += count;
    done += count;
  }
  return true;
}

bool PocketTtsEngine::Step(base::span<const float> embedding,
                           base::span<const float> noise,
                           float& eos_logit,
                           Latent& latent) {
  if (pos_ >= kKvCapacity) {
    return false;
  }
  flow_lm_->input(0).copy_from(embedding);
  base::span<float> cos = flow_lm_->input(1);
  base::span<float> sin = flow_lm_->input(2);
  for (int j = 0; j < kHeadDim / 2; ++j) {
    const double angle =
        pos_ / std::pow(kRopeTheta, j / static_cast<double>(kHeadDim / 2));
    cos[j] = cos[j + kHeadDim / 2] = static_cast<float>(std::cos(angle));
    sin[j] = sin[j + kHeadDim / 2] = static_cast<float>(std::sin(angle));
  }
  flow_lm_->input(6).copy_from(noise);
  if (!flow_lm_->Invoke()) {
    return false;
  }

  base::span<const float> out = flow_lm_->output();
  eos_logit = out[0];
  base::span(latent).copy_from(
      out.subspan(1u, static_cast<size_t>(kLatentDim)));
  const size_t kv_base = 1 + kLatentDim;
  base::span<float> keys = flow_lm_->input(4);
  base::span<float> values = flow_lm_->input(5);
  for (int g = 0; g < kGroups; ++g) {
    const size_t dst = (static_cast<size_t>(g) * kKvCapacity + pos_) * kHeadDim;
    keys.subspan(dst, static_cast<size_t>(kHeadDim))
        .copy_from(
            out.subspan(kv_base + g * kHeadDim, static_cast<size_t>(kHeadDim)));
    values.subspan(dst, static_cast<size_t>(kHeadDim))
        .copy_from(out.subspan(kv_base + kGroups * kHeadDim + g * kHeadDim,
                               static_cast<size_t>(kHeadDim)));
  }
  base::span<float> mask = flow_lm_->input(3);
  for (int h = 0; h < kHeads; ++h) {
    mask[static_cast<size_t>(h) * (kKvCapacity + 1) + pos_] = 0.0f;
  }
  ++pos_;
  return true;
}

namespace {

// The model gives no alignment. Spreads the words of a chunk over its
// duration by their length, with a pause after punctuation.
std::vector<PocketTtsEngine::Word> EstimateWordTimes(
    const std::u16string& text,
    const std::vector<TextRange>& words,
    double offset_sec,
    double duration_sec) {
  std::vector<double> weights;
  double total = 0;
  for (const TextRange& word : words) {
    const char16_t last = text[word.end - 1];
    const bool pause = last == u',' || last == u'.' || last == u'!' ||
                       last == u'?' || last == u';' || last == u':';
    weights.push_back(static_cast<double>(word.end - word.begin) + 1 +
                      (pause ? 3 : 0));
    total += weights.back();
  }
  std::vector<PocketTtsEngine::Word> out;
  double before = 0;
  for (size_t i = 0; i < words.size(); ++i) {
    out.push_back(
        {base::checked_cast<uint32_t>(words[i].begin),
         base::checked_cast<uint32_t>(words[i].end),
         static_cast<float>(offset_sec + duration_sec * before / total)});
    before += weights[i];
  }
  return out;
}

}  // namespace

bool PocketTtsEngine::GenerateAndStream(
    const std::u16string& text,
    const TextChunk& text_chunk,
    const Voice& voice,
    bool first_chunk,
    const scoped_refptr<CancelFlag>& cancelled,
    const ChunkCallback& on_chunk,
    double& offset_sec) {
  base::ElapsedTimer timer;
  const std::vector<int> ids = tokenizer_->Encode(text_chunk.prompt);
  ResetToVoice(voice);
  if (!Prefill(ids)) {
    return false;
  }
  const base::TimeDelta prefill_time = timer.Elapsed();

  // Small first decodes give the first audio sooner. Then 4 frames, 320 ms.
  std::vector<size_t> schedule;
  if (first_chunk) {
    schedule = {1, 2};
  }
  std::vector<Latent> pending;
  size_t frames = 0;
  bool first_piece = true;
  // Sends the first `n` pending latents to the decoder sequence.
  auto post_decode = [&](size_t n) {
    std::vector<Word> words;
    if (first_piece && !text_chunk.words.empty()) {
      // The first word starts with the chunk. The others follow at the end,
      // when the duration of the chunk is known.
      words.push_back({base::checked_cast<uint32_t>(text_chunk.words[0].begin),
                       base::checked_cast<uint32_t>(text_chunk.words[0].end),
                       static_cast<float>(offset_sec)});
    }
    first_piece = false;
    std::vector<Latent> latents(pending.begin(), pending.begin() + n);
    for (Latent& latent : latents) {
      for (int i = 0; i < kLatentDim; ++i) {
        latent[i] = latent[i] * emb_std_[i] + emb_mean_[i];
      }
    }
    RunOnDecoder(&DecodeHost::Decode, std::move(latents), std::move(words),
                 cancelled, on_chunk);
    pending.erase(pending.begin(), pending.begin() + n);
    frames += n;
  };

  const int estimate = static_cast<int>(
      std::ceil((ids.size() / kTokensPerSecond + kGenerationPaddingSeconds) *
                kFrameRate));
  const int max_frames = std::min(estimate, kKvCapacity - pos_ - 1);
  std::vector<float> embedding = bos_input_;
  std::vector<float> noise(kLatentDim);
  const float noise_scale = std::sqrt(kTemperature);
  float eos_logit = 0;
  Latent latent;
  int eos_frame = -1;
  for (int frame = 0; frame < max_frames; ++frame) {
    if (cancelled->data.IsSet()) {
      return true;
    }
    for (float& n : noise) {
      n = Gaussian() * noise_scale;
    }
    if (!Step(embedding, noise, eos_logit, latent)) {
      return false;
    }
    if (eos_logit > kEosThreshold && eos_frame < 0 &&
        frame >= kMinFramesBeforeEos) {
      eos_frame = frame;
    }
    if (eos_frame >= 0 && frame >= eos_frame + text_chunk.frames_after_eos) {
      break;
    }
    pending.push_back(latent);
    for (int o = 0; o < kWidth; ++o) {
      float sum = 0;
      for (int i = 0; i < kLatentDim; ++i) {
        sum += input_projection_[o * kLatentDim + i] * latent[i];
      }
      embedding[o] = sum;
    }
    const size_t want = schedule.empty() ? 4 : schedule.front();
    if (pending.size() >= want) {
      post_decode(want);
      if (!schedule.empty()) {
        schedule.erase(schedule.begin());
      }
    }
  }
  // Flush the rest with the sizes that the graph has.
  while (!pending.empty()) {
    post_decode(pending.size() >= 4 ? 4 : pending.size() >= 2 ? 2 : 1);
  }

  const double duration_sec =
      static_cast<double>(frames) * kSamplesPerFrame / kSampleRate;
  if (text_chunk.words.size() > 1) {
    std::vector<Word> all =
        EstimateWordTimes(text, text_chunk.words, offset_sec, duration_sec);
    RunOnDecoder(&DecodeHost::SendWords,
                 std::vector<Word>(all.begin() + 1, all.end()), cancelled,
                 on_chunk);
  }
  VLOG(1) << "PocketTTS: " << ids.size() << " tokens, " << frames << " frames ("
          << duration_sec << " s): prefill " << prefill_time.InMilliseconds()
          << " ms, LM " << (timer.Elapsed() - prefill_time).InMilliseconds()
          << " ms";
  offset_sec += duration_sec;
  return true;
}

void PocketTtsEngine::Synthesize(const std::u16string& text,
                                 const std::string& voice_id,
                                 scoped_refptr<CancelFlag> cancelled,
                                 ChunkCallback on_chunk,
                                 DoneCallback on_done) {
  const auto voice = voices_.find(voice_id);
  if (voice == voices_.end()) {
    std::move(on_done).Run(false);
    return;
  }
  RunOnDecoder(&DecodeHost::Start, base::TimeTicks::Now());
  double offset_sec = 0;
  bool first_chunk = true;
  bool success = true;
  for (const TextChunk& text_chunk :
       SplitIntoChunks(text, *tokenizer_, kMaxTokensPerChunk, text_rules_)) {
    if (cancelled->data.IsSet()) {
      break;
    }
    if (!GenerateAndStream(text, text_chunk, voice->second, first_chunk,
                           cancelled, on_chunk, offset_sec)) {
      success = false;
      break;
    }
    first_chunk = false;
  }
  RunOnDecoder(&DecodeHost::Finish, success, std::move(on_done));
}

}  // namespace speech_synthesis
