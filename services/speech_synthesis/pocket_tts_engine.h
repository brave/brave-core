/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_SERVICES_SPEECH_SYNTHESIS_POCKET_TTS_ENGINE_H_
#define BRAVE_SERVICES_SPEECH_SYNTHESIS_POCKET_TTS_ENGINE_H_

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/memory_mapped_file.h"
#include "base/functional/callback.h"
#include "base/memory/ref_counted.h"
#include "base/synchronization/atomic_flag.h"
#include "base/threading/sequence_bound.h"
#include "brave/services/speech_synthesis/pocket_tts_text.h"

namespace speech_synthesis {

class PocketTtsGraph;
class PocketTtsStreamingDecoder;
class PocketTtsTokenizer;

// One Mimi latent frame: 80 ms of audio.
using PocketTtsLatent = std::array<float, 32>;

// The files of one language of the Brave PocketTTS LiteRT export
// (pocket-tts-brave-litert), and the shared decoder. See
// local_ai.mojom.PocketTtsModelFiles.
struct PocketTtsFiles {
  PocketTtsFiles();
  PocketTtsFiles(PocketTtsFiles&&);
  PocketTtsFiles& operator=(PocketTtsFiles&&);
  ~PocketTtsFiles();

  // The LM: the signatures "step" and "prefill".
  base::File flow_lm;
  // The shared streaming Mimi decoder (input `denormalized_latents`).
  base::File streaming_decoder;
  base::File token_embeddings;
  base::File input_projection;
  base::File bos_input;
  // The latent statistics of the language. The decoder takes
  // latent x std + mean.
  base::File emb_std;
  base::File emb_mean;
  base::File tokenizer;
  std::vector<std::pair<std::string, base::File>> voices;
  TextRules text_rules;
};

// PocketTTS (Kyutai, 100M) on TFLite with XNNPACK on the CPU. A C++ port of
// PocketTtsSynthesizer.kt (john-rocky/LiteRT-Models, MIT):
//   1. Prefill the KV cache with the voice prompt and then the text tokens.
//   2. Run one autoregressive frame for each 80 ms of audio until EOS. The
//      fused graph runs the flow-LM step and the flow head together.
//   3. Decode the latents. The streaming Mimi decoder turns 1, 2 or 4 frames
//      into audio at a time, on its own sequence, in parallel with the LM.
// The graphs are stateless. This class owns the KV cache, RoPE, the mask,
// the noise and the EOS logic. Use it on one sequence. Calls block.
class PocketTtsEngine {
 public:
  static constexpr int kSampleRate = 24000;

  struct Word {
    // UTF-16 code units in the request text. `end_char` is exclusive.
    uint32_t start_char = 0;
    uint32_t end_char = 0;
    // Seconds from the start of the utterance audio.
    float start_sec = 0;
  };

  struct Chunk {
    Chunk();
    Chunk(Chunk&&);
    Chunk& operator=(Chunk&&);
    ~Chunk();

    std::vector<float> samples;
    std::vector<Word> words;
  };

  using ChunkCallback = base::RepeatingCallback<void(Chunk)>;
  using DoneCallback = base::OnceCallback<void(bool success)>;
  using CancelFlag = base::RefCountedData<base::AtomicFlag>;

  // `decoder_threads` > 0 runs the streaming decoder on its own sequence, in
  // parallel with the LM. 0 runs it between the LM steps.
  static std::unique_ptr<PocketTtsEngine> Create(PocketTtsFiles files,
                                                 int num_threads,
                                                 int decoder_threads);

  PocketTtsEngine(const PocketTtsEngine&) = delete;
  PocketTtsEngine& operator=(const PocketTtsEngine&) = delete;
  ~PocketTtsEngine();

  // Replaces the language: the LM, the prefill graph, the tokenizer, the
  // embeddings, the voices and the text rules. Keeps the decoder and the
  // thread counts, so the decoder files of `files` are not used. On failure
  // the engine has no language until a call succeeds.
  bool LoadLanguage(PocketTtsFiles files);

  std::vector<std::string> GetVoiceIds() const;

  // Synthesizes `text`. Calls `on_chunk` for each piece of audio, then
  // `on_done` with false on failure. Stops early and reports success when
  // `cancelled` is set. With the streaming decoder, the callbacks run on the
  // decoder sequence, after this call returns. Thus they must be safe to run
  // on any sequence (for example base::BindPostTask).
  void Synthesize(const std::u16string& text,
                  const std::string& voice_id,
                  scoped_refptr<CancelFlag> cancelled,
                  ChunkCallback on_chunk,
                  DoneCallback on_done);

 private:
  using Latent = PocketTtsLatent;
  class DecodeHost;

  struct Voice {
    Voice();
    Voice(Voice&&);
    Voice& operator=(Voice&&);
    ~Voice();

    int length = 0;
    // The voice file: int32 length, then K and V as fp16 [96 groups][length]
    // [64], de-interleaved for the graph's RoPE. Converted to fp32 when an
    // utterance starts, so that many voices take little memory.
    std::unique_ptr<base::MemoryMappedFile> file;
  };

  PocketTtsEngine();

  bool Init(PocketTtsFiles files, int num_threads, int decoder_threads);
  bool InitDecoder(PocketTtsFiles& files, int decoder_threads);
  // Runs `method` of the decode host: posts it to the decoder sequence, or
  // runs it now when the decoder has no sequence of its own.
  template <typename Method, typename... Args>
  void RunOnDecoder(Method method, Args&&... args);
  void ResetToVoice(const Voice& voice);
  // Adds the text tokens to the KV cache with the prefill graph, in calls of
  // up to 64 tokens.
  bool Prefill(const std::vector<int>& token_ids);
  // One autoregressive frame at `pos_`. Appends this frame's K and V.
  bool Step(base::span<const float> embedding,
            base::span<const float> noise,
            float& eos_logit,
            Latent& latent);
  // Generates one sentence chunk and sends its audio to `on_chunk` as the
  // streaming decoder makes it. `first_chunk` selects small first decodes for
  // a short time to the first audio. Adds the chunk's duration to
  // `offset_sec`.
  bool GenerateAndStream(const std::u16string& text,
                         const TextChunk& text_chunk,
                         const Voice& voice,
                         bool first_chunk,
                         const scoped_refptr<CancelFlag>& cancelled,
                         const ChunkCallback& on_chunk,
                         double& offset_sec);
  std::vector<float> EmbeddingRow(int token_id) const;

  std::unique_ptr<PocketTtsGraph> flow_lm_;
  // Uses the KV cache inputs of `flow_lm_`, so it goes away first.
  std::unique_ptr<PocketTtsGraph> prefill_;
  // The streaming decoder: on its own sequence, or on this one.
  base::SequenceBound<DecodeHost> decode_host_;
  std::unique_ptr<DecodeHost> inline_decode_host_;
  std::unique_ptr<PocketTtsTokenizer> tokenizer_;

  int num_threads_ = 1;

  std::unique_ptr<base::MemoryMappedFile>
      token_embeddings_;  // fp16 [vocab][1024]
  size_t vocab_size_ = 0;
  std::vector<float> input_projection_;  // [1024][32]
  std::vector<float> bos_input_;         // [1024]
  std::vector<float> emb_std_;           // [32]
  std::vector<float> emb_mean_;          // [32]
  base::flat_map<std::string, Voice> voices_;
  TextRules text_rules_;

  // Next free position in the KV cache.
  int pos_ = 0;
};

}  // namespace speech_synthesis

#endif  // BRAVE_SERVICES_SPEECH_SYNTHESIS_POCKET_TTS_ENGINE_H_
