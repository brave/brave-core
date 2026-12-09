/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_SERVICES_SPEECH_RECOGNITION_NEMOTRON_LITERT_ENGINE_H_
#define BRAVE_SERVICES_SPEECH_RECOGNITION_NEMOTRON_LITERT_ENGINE_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/memory_mapped_file.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "third_party/litert/src/litert/cc/litert_compiled_model.h"
#include "third_party/litert/src/litert/cc/litert_environment.h"
#include "third_party/litert/src/litert/cc/litert_tensor_buffer.h"

namespace speech_recognition {

// The streaming contract of the Nemotron LiteRT files that
// brave-experiments/brave-brain makes (stt-litert-prototype/CONTRACT.md):
// NeMo's cache-aware streaming with 560 ms chunks, for the English
// nemotron-speech-streaming-en-0.6b and the multilingual
// nemotron-3.5-asr-streaming-0.6b. One chunk adds 56 mel frames (560 ms) and
// gives 7 encoder frames. The attention cache, the vocabulary and the language
// prompt differ between the two models. NemotronLitertModel reads them from
// the graph shapes.
inline constexpr int kSampleRateHz = 16000;
inline constexpr size_t kHop = 160;
inline constexpr size_t kFft = 512;
inline constexpr size_t kWindow = 400;
inline constexpr size_t kMelFramesFirst = 49;
inline constexpr size_t kMelFramesNext = 56;
// Mel window 0 starts at sample 0 (the graph adds NeMo's center padding).
// Window k >= 1 starts kFft / 2 samples before its first frame.
inline constexpr size_t kSamplesFirst =
    (kMelFramesFirst - 1) * kHop + kWindow / 2;  // 7,880
inline constexpr size_t kSamplesNext =
    (kMelFramesNext - 1) * kHop + kFft - (kFft - kWindow) / 2;  // 9,256
inline constexpr size_t kMels = 128;
// The mel frames of the chunk before that `pre` reads again (NeMo's
// pre_encode_cache_size).
inline constexpr size_t kPreCacheFrames = 9;
// NeMo's streaming buffer runs no chunk after the first with fewer new mel
// frames (sampling_frames).
inline constexpr size_t kMinMelFramesNext = 8;
inline constexpr size_t kHidden = 1024;
inline constexpr size_t kLayers = 24;
inline constexpr size_t kFramesPerChunk = 7;
inline constexpr size_t kConvCache = 8;
inline constexpr size_t kEncoderDim = 640;
inline constexpr size_t kDecoderLayers = 2;
inline constexpr size_t kDecoderDim = 640;
inline constexpr int kMaxSymbolsPerFrame = 10;

// One .tflite file compiled for the CPU, with one set of input and output
// buffers for each signature. The buffers are scratch space: a stream writes
// its inputs, runs, and reads the outputs in one task, so streams can share
// them.
class LitertGraph {
 public:
  struct Signature {
    Signature();
    Signature(Signature&&);
    Signature& operator=(Signature&&);
    ~Signature();

    size_t index = 0;
    std::vector<litert::TensorBuffer> inputs;
    std::vector<litert::TensorBuffer> outputs;
    base::flat_map<std::string, size_t> input_index;
    base::flat_map<std::string, size_t> output_index;
  };

  // Maps `file` and compiles it. nullptr on failure.
  static std::unique_ptr<LitertGraph> Create(const litert::Environment& env,
                                             base::File file,
                                             int num_threads);
  ~LitertGraph();

  LitertGraph(const LitertGraph&) = delete;
  LitertGraph& operator=(const LitertGraph&) = delete;

  // nullptr when the file has no signature `name`.
  Signature* GetSignature(std::string_view name);

  // nullptr when the signature has no such input or output.
  litert::TensorBuffer* Input(Signature& signature, std::string_view name);
  litert::TensorBuffer* Output(Signature& signature, std::string_view name);

  bool Run(Signature& signature);
  // Runs with buffers that the caller owns, in the signature's order.
  bool Run(const Signature& signature,
           base::span<const litert::TensorBuffer> inputs,
           base::span<const litert::TensorBuffer> outputs);

  litert::CompiledModel& model() { return *model_; }

 private:
  LitertGraph();

  // Keep the mapping before model_: model_ aliases it.
  base::MemoryMappedFile mapped_;
  std::optional<litert::CompiledModel> model_;
  base::flat_map<std::string, Signature> signatures_;
};

// The loaded model: four graphs and the token pieces, shared by all streams.
// The English model and the multilingual model use the same graphs. The
// multilingual conformer has one more input, one_hot [1, prompts], the
// language prompt.
class NemotronLitertModel {
 public:
  struct Files {
    Files();
    Files(Files&&);
    Files& operator=(Files&&);
    ~Files();

    base::File mel;
    base::File pre;
    base::File conformer;
    base::File decoder;
    base::File tokens;
    // prompts.json: {"<locale>": <prompt id>, ...}, the prompt_dictionary of
    // the checkpoint's processor_config.json. Only for a model with prompts.
    base::File prompts;
  };

  // `num_threads` is for the conformer. The other graphs are small and run on
  // one thread. nullptr on failure.
  static std::unique_ptr<NemotronLitertModel> Create(Files files,
                                                     int num_threads);
  ~NemotronLitertModel();

  NemotronLitertModel(const NemotronLitertModel&) = delete;
  NemotronLitertModel& operator=(const NemotronLitertModel&) = delete;

  LitertGraph& mel() { return *mel_; }
  LitertGraph& pre() { return *pre_; }
  LitertGraph& conformer() { return *conformer_; }
  LitertGraph& decoder() { return *decoder_; }
  const std::vector<std::string>& pieces() const { return pieces_; }

  // The encoder frames of the attention cache: 70 for English, 56 for the
  // multilingual model.
  size_t attention_cache() const { return attention_cache_; }
  // The joint's logits: the tokens and the blank, which is the last one.
  size_t vocab() const { return vocab_; }
  int blank() const { return static_cast<int>(vocab_) - 1; }
  // The size of the conformer's one_hot input, or 0 when it has none.
  size_t prompts() const { return prompts_; }

  // The prompt id for `language`, a BCP 47 tag. It tries the tag, then its
  // language subtag ("es-MX" gives "es"), then "auto". nullopt when the model
  // has no prompts or no entry matches.
  std::optional<int> GetPromptId(std::string_view language) const;

 private:
  NemotronLitertModel();

  // Keep environment_ first: the compiled models refer to it.
  std::optional<litert::Environment> environment_;
  std::unique_ptr<LitertGraph> mel_;
  std::unique_ptr<LitertGraph> pre_;
  std::unique_ptr<LitertGraph> conformer_;
  std::unique_ptr<LitertGraph> decoder_;
  std::vector<std::string> pieces_;
  size_t attention_cache_ = 0;
  size_t vocab_ = 0;
  size_t prompts_ = 0;
  // Lowercase locale tags.
  base::flat_map<std::string, int> prompt_ids_;
};

// One recognition. Feed 16 kHz mono samples with AddAudio() and call Finish()
// at the end of the audio. Each full chunk runs as soon as its samples are
// present. Finish() runs the last chunks with their real mel frames only, as
// NeMo's streaming buffer does.
class NemotronLitertStream {
 public:
  // `prompt_id` is the language prompt. A model with prompts needs one, a
  // model without prompts takes none. nullptr when the buffers cannot be made
  // or the prompt does not fit the model.
  static std::unique_ptr<NemotronLitertStream> Create(
      NemotronLitertModel& model,
      std::optional<int> prompt_id = std::nullopt);
  ~NemotronLitertStream();

  NemotronLitertStream(const NemotronLitertStream&) = delete;
  NemotronLitertStream& operator=(const NemotronLitertStream&) = delete;

  // Returns the number of chunks that ran, or nullopt on failure.
  std::optional<size_t> AddAudio(base::span<const float> samples);
  bool Finish();

  std::string Transcript() const;
  size_t chunks() const { return chunk_index_; }

 private:
  struct ConformerBuffers {
    ConformerBuffers();
    ConformerBuffers(ConformerBuffers&&);
    ConformerBuffers& operator=(ConformerBuffers&&);
    ~ConformerBuffers();

    std::vector<litert::TensorBuffer> inputs;
    std::vector<litert::TensorBuffer> outputs;
  };

  explicit NemotronLitertStream(NemotronLitertModel& model);
  bool Init(std::optional<int> prompt_id);

  // The first sample of chunk `index` in the stream.
  static size_t ChunkStart(size_t index);
  static size_t ChunkSamples(size_t index);
  // The first mel frame of chunk `index`, and its number of mel frames.
  static size_t ChunkFirstFrame(size_t index);
  static size_t ChunkFrames(size_t index);
  // Runs the next chunk. `new_frames` of its mel frames are audio, and
  // `valid_samples` of its window's samples.
  bool RunChunk(size_t new_frames, size_t valid_samples);
  bool Decode(base::span<const float> frames, size_t count);

  const raw_ref<NemotronLitertModel> model_;
  raw_ptr<LitertGraph::Signature> mel_first_ = nullptr;
  raw_ptr<LitertGraph::Signature> mel_next_ = nullptr;
  raw_ptr<LitertGraph::Signature> pre_first_ = nullptr;
  raw_ptr<LitertGraph::Signature> pre_next_ = nullptr;
  raw_ptr<LitertGraph::Signature> conformer_ = nullptr;
  raw_ptr<LitertGraph::Signature> predict_ = nullptr;
  raw_ptr<LitertGraph::Signature> joint_ = nullptr;

  // The samples from `buffer_start_` on. Older ones are dropped.
  std::vector<float> samples_;
  size_t buffer_start_ = 0;
  size_t total_samples_ = 0;
  size_t chunk_index_ = 0;
  bool finished_ = false;

  // The last kPreCacheFrames mel frames of the chunk before, time-major.
  std::vector<float> mel_cache_;

  // Two sets of conformer buffers. The cache outputs of one set are the cache
  // inputs of the other, so the caches move between chunks without a copy.
  ConformerBuffers conformer_buffers_[2];

  // RNN-T state.
  std::vector<float> dec_out_;
  std::vector<float> h_;
  std::vector<float> c_;
  std::vector<int> ids_;
};

}  // namespace speech_recognition

#endif  // BRAVE_SERVICES_SPEECH_RECOGNITION_NEMOTRON_LITERT_ENGINE_H_
