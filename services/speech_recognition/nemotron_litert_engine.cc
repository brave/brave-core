/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/services/speech_recognition/nemotron_litert_engine.h"

#include <algorithm>
#include <utility>

#include "base/containers/span.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/memory/ptr_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/timer/elapsed_timer.h"
#include "base/values.h"
#include "third_party/litert/src/litert/cc/litert_environment_options.h"
#include "third_party/litert/src/litert/cc/litert_options.h"
#include "third_party/litert/src/litert/cc/options/litert_cpu_options.h"

namespace speech_recognition {

namespace {

// U+2581, the SentencePiece word boundary.
constexpr char kWordBoundary[] = "\xE2\x96\x81";

bool WriteFloats(litert::TensorBuffer* buffer, base::span<const float> data) {
  return buffer && buffer->Write<float>(
                       litert::Span<const float>(data.data(), data.size()));
}

bool ReadFloats(litert::TensorBuffer* buffer, base::span<float> data) {
  return buffer &&
         buffer->Read<float>(litert::Span<float>(data.data(), data.size()));
}

bool WriteInt(litert::TensorBuffer* buffer, int32_t value) {
  return buffer &&
         buffer->Write<int32_t>(litert::Span<const int32_t>(&value, 1));
}

bool ReadInt(litert::TensorBuffer* buffer, int32_t& value) {
  return buffer && buffer->Read<int32_t>(litert::Span<int32_t>(&value, 1));
}

// The float count of `buffer`, or 0.
size_t FloatCount(litert::TensorBuffer* buffer) {
  if (!buffer) {
    return 0;
  }
  auto size = buffer->PackedSize();
  return size ? *size / sizeof(float) : 0;
}

// "<piece> <id>" on each line, as tokens.txt of the ORT-Web model. The ids
// are below `vocab`.
std::optional<std::vector<std::string>> ParseTokens(base::File& file,
                                                    size_t vocab) {
  if (!file.IsValid()) {
    return std::nullopt;
  }
  const int64_t length = file.GetLength();
  if (length <= 0 || length > 1 << 20) {
    return std::nullopt;
  }
  std::string contents(static_cast<size_t>(length), '\0');
  if (!file.ReadAndCheck(0, base::as_writable_byte_span(contents))) {
    return std::nullopt;
  }
  std::vector<std::string> pieces(vocab);
  size_t count = 0;
  for (std::string_view line : base::SplitStringPiece(
           contents, "\n", base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    const size_t space = line.rfind(' ');
    int id = 0;
    if (space == std::string_view::npos ||
        !base::StringToInt(line.substr(space + 1), &id) || id < 0 ||
        static_cast<size_t>(id) >= vocab) {
      return std::nullopt;
    }
    pieces[static_cast<size_t>(id)] = std::string(line.substr(0, space));
    ++count;
  }
  if (count == 0) {
    return std::nullopt;
  }
  return pieces;
}

// prompts.json: {"<locale>": <prompt id>, ...}. The ids are below `prompts`.
// The keys become lowercase.
std::optional<base::flat_map<std::string, int>> ParsePrompts(base::File& file,
                                                             size_t prompts) {
  if (!file.IsValid()) {
    return std::nullopt;
  }
  const int64_t length = file.GetLength();
  if (length <= 0 || length > 1 << 16) {
    return std::nullopt;
  }
  std::string contents(static_cast<size_t>(length), '\0');
  if (!file.ReadAndCheck(0, base::as_writable_byte_span(contents))) {
    return std::nullopt;
  }
  std::optional<base::DictValue> dict =
      base::JSONReader::ReadDict(contents, base::JSON_PARSE_RFC);
  if (!dict || dict->empty()) {
    return std::nullopt;
  }
  base::flat_map<std::string, int> ids;
  for (const auto [tag, value] : *dict) {
    if (!value.is_int() || value.GetInt() < 0 ||
        static_cast<size_t>(value.GetInt()) >= prompts) {
      return std::nullopt;
    }
    ids[base::ToLowerASCII(tag)] = value.GetInt();
  }
  return ids;
}

// A language tag piece such as "<es-US>". The multilingual model can emit
// one, often at the end of a segment. It is not text.
bool IsTagPiece(std::string_view piece) {
  return piece.size() > 2 && piece.front() == '<' && piece.back() == '>';
}

}  // namespace

// ---------------------------------------------------------------- LitertGraph

LitertGraph::Signature::Signature() = default;
LitertGraph::Signature::Signature(Signature&&) = default;
LitertGraph::Signature& LitertGraph::Signature::operator=(Signature&&) =
    default;
LitertGraph::Signature::~Signature() = default;

LitertGraph::LitertGraph() = default;
LitertGraph::~LitertGraph() = default;

// static
std::unique_ptr<LitertGraph> LitertGraph::Create(const litert::Environment& env,
                                                 base::File file,
                                                 int num_threads) {
  auto graph = base::WrapUnique(new LitertGraph());
  if (!file.IsValid() || !graph->mapped_.Initialize(std::move(file))) {
    LOG(ERROR) << "NemotronLitert: cannot map a model file";
    return nullptr;
  }

  auto options = litert::Options::Create();
  if (!options) {
    return nullptr;
  }
  options->SetHardwareAccelerators(litert::HwAccelerators::kCpu);
  auto cpu_options = options->GetCpuOptions();
  if (!cpu_options || !cpu_options->SetNumThreads(num_threads)) {
    LOG(ERROR) << "NemotronLitert: cannot set num_threads=" << num_threads;
    return nullptr;
  }

  const base::span<const uint8_t> bytes = graph->mapped_.bytes();
  auto model = litert::CompiledModel::Create(
      env, litert::BufferRef<uint8_t>(bytes.data(), bytes.size()), *options);
  if (!model) {
    LOG(ERROR) << "NemotronLitert: CompiledModel::Create failed: "
               << model.Error().Message();
    return nullptr;
  }
  graph->model_ = std::move(*model);

  auto keys = graph->model_->GetSignatureKeys();
  if (!keys) {
    return nullptr;
  }
  for (size_t i = 0; i < keys->size(); ++i) {
    Signature signature;
    signature.index = i;
    auto input_names = graph->model_->GetSignatureInputNames(i);
    auto output_names = graph->model_->GetSignatureOutputNames(i);
    auto inputs = graph->model_->CreateInputBuffers(i);
    auto outputs = graph->model_->CreateOutputBuffers(i);
    if (!input_names || !output_names || !inputs || !outputs ||
        input_names->size() != inputs->size() ||
        output_names->size() != outputs->size()) {
      LOG(ERROR) << "NemotronLitert: cannot make the buffers of signature "
                 << (*keys)[i];
      return nullptr;
    }
    for (size_t j = 0; j < input_names->size(); ++j) {
      signature.input_index[std::string((*input_names)[j])] = j;
    }
    for (size_t j = 0; j < output_names->size(); ++j) {
      signature.output_index[std::string((*output_names)[j])] = j;
    }
    signature.inputs = std::move(*inputs);
    signature.outputs = std::move(*outputs);
    graph->signatures_.emplace(std::string((*keys)[i]), std::move(signature));
  }
  return graph;
}

LitertGraph::Signature* LitertGraph::GetSignature(std::string_view name) {
  auto it = signatures_.find(name);
  return it == signatures_.end() ? nullptr : &it->second;
}

litert::TensorBuffer* LitertGraph::Input(Signature& signature,
                                         std::string_view name) {
  auto it = signature.input_index.find(name);
  return it == signature.input_index.end() ? nullptr
                                           : &signature.inputs[it->second];
}

litert::TensorBuffer* LitertGraph::Output(Signature& signature,
                                          std::string_view name) {
  auto it = signature.output_index.find(name);
  return it == signature.output_index.end() ? nullptr
                                            : &signature.outputs[it->second];
}

bool LitertGraph::Run(Signature& signature) {
  return Run(signature, signature.inputs, signature.outputs);
}

bool LitertGraph::Run(const Signature& signature,
                      base::span<const litert::TensorBuffer> inputs,
                      base::span<const litert::TensorBuffer> outputs) {
  auto result = model_->Run(
      signature.index,
      litert::Span<const litert::TensorBuffer>(inputs.data(), inputs.size()),
      litert::Span<const litert::TensorBuffer>(outputs.data(), outputs.size()));
  if (!result) {
    LOG(ERROR) << "NemotronLitert: Run failed: " << result.Error().Message();
    return false;
  }
  return true;
}

// -------------------------------------------------------- NemotronLitertModel

NemotronLitertModel::Files::Files() = default;
NemotronLitertModel::Files::Files(Files&&) = default;
NemotronLitertModel::Files& NemotronLitertModel::Files::operator=(Files&&) =
    default;
NemotronLitertModel::Files::~Files() = default;

NemotronLitertModel::NemotronLitertModel() = default;
NemotronLitertModel::~NemotronLitertModel() = default;

// static
std::unique_ptr<NemotronLitertModel> NemotronLitertModel::Create(
    Files files,
    int num_threads) {
  base::ElapsedTimer timer;
  auto model = base::WrapUnique(new NemotronLitertModel());

  std::vector<litert::EnvironmentOptions::Option> env_options;
  auto environment = litert::Environment::Create(litert::EnvironmentOptions(
      litert::Span<const litert::EnvironmentOptions::Option>(
          env_options.data(), env_options.size())));
  if (!environment) {
    LOG(ERROR) << "NemotronLitert: cannot create the environment: "
               << environment.Error().Message();
    return nullptr;
  }
  model->environment_ = std::move(*environment);

  model->mel_ = LitertGraph::Create(*model->environment_, std::move(files.mel),
                                    /*num_threads=*/1);
  model->pre_ = LitertGraph::Create(*model->environment_, std::move(files.pre),
                                    /*num_threads=*/1);
  model->conformer_ = LitertGraph::Create(
      *model->environment_, std::move(files.conformer), num_threads);
  model->decoder_ = LitertGraph::Create(
      *model->environment_, std::move(files.decoder), /*num_threads=*/1);
  if (!model->mel_ || !model->pre_ || !model->conformer_ || !model->decoder_) {
    return nullptr;
  }

  // A stream checks the shapes it uses. Check here that every signature is
  // present, so that a wrong file fails the load, not the first recognition.
  LitertGraph::Signature* conformer =
      model->conformer_->GetSignature("conformer");
  LitertGraph::Signature* joint = model->decoder_->GetSignature("joint");
  if (!model->mel_->GetSignature("mel_first") ||
      !model->mel_->GetSignature("mel") ||
      !model->pre_->GetSignature("pre_first") ||
      !model->pre_->GetSignature("pre") || !conformer ||
      !model->decoder_->GetSignature("predict") || !joint) {
    LOG(ERROR) << "NemotronLitert: a model file has no expected signature";
    return nullptr;
  }

  // The values that differ between the English and the multilingual model.
  // The attention cache holds the projected keys and values of each layer:
  // [1, layers, frames, 2 * hidden].
  const size_t cache_floats =
      FloatCount(model->conformer_->Input(*conformer, "cache_last_channel"));
  model->attention_cache_ = cache_floats / (kLayers * 2 * kHidden);
  model->vocab_ = FloatCount(model->decoder_->Output(*joint, "logits"));
  model->prompts_ = FloatCount(model->conformer_->Input(*conformer, "one_hot"));
  if (model->attention_cache_ == 0 ||
      cache_floats != model->attention_cache_ * kLayers * 2 * kHidden ||
      model->vocab_ < 2) {
    LOG(ERROR) << "NemotronLitert: unexpected conformer or decoder shapes";
    return nullptr;
  }
  auto pieces = ParseTokens(files.tokens, model->vocab_);
  if (!pieces) {
    LOG(ERROR) << "NemotronLitert: cannot read tokens.txt";
    return nullptr;
  }
  model->pieces_ = std::move(*pieces);
  if (model->prompts_ > 0) {
    auto prompt_ids = ParsePrompts(files.prompts, model->prompts_);
    if (!prompt_ids) {
      LOG(ERROR) << "NemotronLitert: cannot read prompts.json";
      return nullptr;
    }
    model->prompt_ids_ = std::move(*prompt_ids);
  }
  LOG(WARNING) << "NemotronLitert: model loaded in "
               << timer.Elapsed().InMilliseconds()
               << " ms, conformer threads=" << num_threads
               << ", attention cache " << model->attention_cache_ << ", vocab "
               << model->vocab_ << ", prompts " << model->prompts_;
  return model;
}

std::optional<int> NemotronLitertModel::GetPromptId(
    std::string_view language) const {
  if (prompts_ == 0) {
    return std::nullopt;
  }
  const std::string tag = base::ToLowerASCII(language);
  auto it = prompt_ids_.find(tag);
  if (it == prompt_ids_.end()) {
    it = prompt_ids_.find(tag.substr(0, tag.find_first_of("-_")));
  }
  if (it == prompt_ids_.end()) {
    it = prompt_ids_.find("auto");
  }
  if (it == prompt_ids_.end()) {
    return std::nullopt;
  }
  return it->second;
}

// ------------------------------------------------------- NemotronLitertStream

NemotronLitertStream::ConformerBuffers::ConformerBuffers() = default;
NemotronLitertStream::ConformerBuffers::ConformerBuffers(ConformerBuffers&&) =
    default;
NemotronLitertStream::ConformerBuffers&
NemotronLitertStream::ConformerBuffers::operator=(ConformerBuffers&&) = default;
NemotronLitertStream::ConformerBuffers::~ConformerBuffers() = default;

NemotronLitertStream::NemotronLitertStream(NemotronLitertModel& model)
    : model_(model) {}

NemotronLitertStream::~NemotronLitertStream() = default;

// static
std::unique_ptr<NemotronLitertStream> NemotronLitertStream::Create(
    NemotronLitertModel& model,
    std::optional<int> prompt_id) {
  auto stream = base::WrapUnique(new NemotronLitertStream(model));
  if (!stream->Init(prompt_id)) {
    return nullptr;
  }
  return stream;
}

bool NemotronLitertStream::Init(std::optional<int> prompt_id) {
  mel_first_ = model_->mel().GetSignature("mel_first");
  mel_next_ = model_->mel().GetSignature("mel");
  pre_first_ = model_->pre().GetSignature("pre_first");
  pre_next_ = model_->pre().GetSignature("pre");
  conformer_ = model_->conformer().GetSignature("conformer");
  predict_ = model_->decoder().GetSignature("predict");
  joint_ = model_->decoder().GetSignature("joint");
  if (!mel_first_ || !mel_next_ || !pre_first_ || !pre_next_ || !conformer_ ||
      !predict_ || !joint_) {
    return false;
  }

  LitertGraph& mel = model_->mel();
  LitertGraph& pre = model_->pre();
  if (FloatCount(mel.Output(*mel_first_, "mel")) != kMelFramesFirst * kMels ||
      FloatCount(mel.Output(*mel_next_, "mel")) != kMelFramesNext * kMels ||
      FloatCount(mel.Input(*mel_first_, "pcm")) != kSamplesFirst ||
      FloatCount(mel.Input(*mel_next_, "pcm")) != kSamplesNext ||
      FloatCount(pre.Input(*pre_first_, "mel")) != kMelFramesFirst * kMels ||
      FloatCount(pre.Input(*pre_next_, "mel")) !=
          (kPreCacheFrames + kMelFramesNext) * kMels ||
      FloatCount(pre.Output(*pre_first_, "embeds")) !=
          kFramesPerChunk * kHidden ||
      FloatCount(pre.Output(*pre_next_, "embeds")) !=
          kFramesPerChunk * kHidden) {
    LOG(ERROR) << "NemotronLitert: unexpected mel or pre-encode shapes";
    return false;
  }
  mel_cache_.assign(kPreCacheFrames * kMels, 0.f);

  // Two buffer sets for the conformer. Set 1 reads its caches from set 0's
  // cache outputs and writes them to set 0's cache inputs.
  litert::CompiledModel& conformer = model_->conformer().model();
  for (auto& buffers : conformer_buffers_) {
    auto inputs = conformer.CreateInputBuffers(conformer_->index);
    auto outputs = conformer.CreateOutputBuffers(conformer_->index);
    if (!inputs || !outputs) {
      return false;
    }
    buffers.inputs = std::move(*inputs);
    buffers.outputs = std::move(*outputs);
  }
  static constexpr std::pair<const char*, const char*> kCaches[] = {
      {"cache_last_channel", "cache_last_channel_next"},
      {"cache_last_time", "cache_last_time_next"},
      {"cache_last_channel_len", "cache_last_channel_next_len"}};
  for (const auto& [input_name, output_name] : kCaches) {
    auto in = conformer_->input_index.find(input_name);
    auto out = conformer_->output_index.find(output_name);
    if (in == conformer_->input_index.end() ||
        out == conformer_->output_index.end()) {
      return false;
    }
    auto set0_out = conformer_buffers_[0].outputs[out->second].Duplicate();
    auto set0_in = conformer_buffers_[0].inputs[in->second].Duplicate();
    if (!set0_out || !set0_in) {
      return false;
    }
    conformer_buffers_[1].inputs[in->second] = std::move(*set0_out);
    conformer_buffers_[1].outputs[out->second] = std::move(*set0_in);
    // The caches start as zeros, with a cache length of 0.
    if (!conformer_buffers_[0].inputs[in->second].Clear()) {
      return false;
    }
  }
  if (FloatCount(model_->conformer().Input(*conformer_, "cache_last_time")) !=
          kLayers * kHidden * kConvCache ||
      FloatCount(model_->conformer().Input(*conformer_, "embeds")) !=
          kFramesPerChunk * kHidden ||
      !conformer_->input_index.contains("embeds_len") ||
      !conformer_->output_index.contains("encoded_len") ||
      FloatCount(model_->conformer().Output(*conformer_, "enc_proj")) !=
          kFramesPerChunk * kEncoderDim) {
    LOG(ERROR) << "NemotronLitert: unexpected conformer shapes";
    return false;
  }

  // The language prompt is the same for every chunk, so both buffer sets get
  // it once.
  if (model_->prompts() > 0) {
    if (!prompt_id || *prompt_id < 0 ||
        static_cast<size_t>(*prompt_id) >= model_->prompts()) {
      LOG(ERROR) << "NemotronLitert: the model needs a language prompt";
      return false;
    }
    std::vector<float> one_hot(model_->prompts(), 0.f);
    one_hot[static_cast<size_t>(*prompt_id)] = 1.f;
    const size_t one_hot_index = conformer_->input_index.at("one_hot");
    for (auto& buffers : conformer_buffers_) {
      if (!WriteFloats(&buffers.inputs[one_hot_index], one_hot)) {
        return false;
      }
    }
  } else if (prompt_id) {
    LOG(ERROR) << "NemotronLitert: the model has no language prompt";
    return false;
  }

  // The RNN-T predictor starts from the blank token and zero LSTM state.
  dec_out_.resize(kDecoderDim);
  h_.assign(kDecoderLayers * kDecoderDim, 0.f);
  c_.assign(kDecoderLayers * kDecoderDim, 0.f);
  LitertGraph& decoder = model_->decoder();
  const int32_t blank = model_->blank();
  litert::TensorBuffer* token = decoder.Input(*predict_, "token");
  if (!token ||
      !token->Write<int32_t>(litert::Span<const int32_t>(&blank, 1)) ||
      !WriteFloats(decoder.Input(*predict_, "h"), h_) ||
      !WriteFloats(decoder.Input(*predict_, "c"), c_) ||
      !decoder.Run(*predict_) ||
      !ReadFloats(decoder.Output(*predict_, "dec_out"), dec_out_) ||
      !ReadFloats(decoder.Output(*predict_, "h_out"), h_) ||
      !ReadFloats(decoder.Output(*predict_, "c_out"), c_)) {
    return false;
  }
  return true;
}

// static
size_t NemotronLitertStream::ChunkStart(size_t index) {
  if (index == 0) {
    return 0;
  }
  return (kMelFramesFirst + kMelFramesNext * (index - 1)) * kHop - kFft / 2;
}

// static
size_t NemotronLitertStream::ChunkSamples(size_t index) {
  return index == 0 ? kSamplesFirst : kSamplesNext;
}

// static
size_t NemotronLitertStream::ChunkFirstFrame(size_t index) {
  return index == 0 ? 0 : kMelFramesFirst + kMelFramesNext * (index - 1);
}

// static
size_t NemotronLitertStream::ChunkFrames(size_t index) {
  return index == 0 ? kMelFramesFirst : kMelFramesNext;
}

std::optional<size_t> NemotronLitertStream::AddAudio(
    base::span<const float> samples) {
  if (finished_) {
    return std::nullopt;
  }
  samples_.insert(samples_.end(), samples.begin(), samples.end());
  total_samples_ += samples.size();
  size_t ran = 0;
  while (total_samples_ >=
         ChunkStart(chunk_index_) + ChunkSamples(chunk_index_)) {
    if (!RunChunk(ChunkFrames(chunk_index_), ChunkSamples(chunk_index_))) {
      return std::nullopt;
    }
    ++ran;
  }
  return ran;
}

bool NemotronLitertStream::Finish() {
  if (finished_) {
    return true;
  }
  finished_ = true;
  // The mel frames of the audio, with center framing as NeMo's preprocessor.
  const size_t mel_frames = 1 + total_samples_ / kHop;
  while (true) {
    const size_t first_frame = ChunkFirstFrame(chunk_index_);
    if (mel_frames <= first_frame) {
      break;
    }
    const size_t new_frames =
        std::min(mel_frames - first_frame, ChunkFrames(chunk_index_));
    if (chunk_index_ > 0 && new_frames < kMinMelFramesNext) {
      break;
    }
    const size_t start = ChunkStart(chunk_index_);
    const size_t valid =
        total_samples_ > start
            ? std::min(total_samples_ - start, ChunkSamples(chunk_index_))
            : 0;
    if (!RunChunk(new_frames, valid)) {
      return false;
    }
  }
  return true;
}

bool NemotronLitertStream::RunChunk(size_t new_frames, size_t valid_samples) {
  base::ElapsedTimer timer;
  const bool first = chunk_index_ == 0;
  const size_t start = ChunkStart(chunk_index_);
  const size_t count = ChunkSamples(chunk_index_);
  const size_t frames = ChunkFrames(chunk_index_);
  CHECK_GE(start, buffer_start_);
  CHECK_LE(new_frames, frames);

  // The window's samples, with zeros past the end of the audio.
  std::vector<float> pcm(count, 0.f);
  const size_t offset = start - buffer_start_;
  if (offset < samples_.size()) {
    const size_t available = std::min(count, samples_.size() - offset);
    std::copy_n(samples_.begin() + offset, available, pcm.begin());
  }

  // The input of `pre`: the cached mel frames of the chunk before, then this
  // chunk's frames. The frames past the audio stay zero.
  const size_t cached = first ? 0 : kPreCacheFrames;
  std::vector<float> mel_frames((cached + frames) * kMels, 0.f);
  std::copy(mel_cache_.begin(), mel_cache_.begin() + cached * kMels,
            mel_frames.begin());
  LitertGraph& mel = model_->mel();
  LitertGraph::Signature& mel_signature = first ? *mel_first_ : *mel_next_;
  if (!WriteFloats(mel.Input(mel_signature, "pcm"), pcm) ||
      !WriteInt(mel.Input(mel_signature, "valid"),
                static_cast<int32_t>(valid_samples)) ||
      !mel.Run(mel_signature) ||
      !ReadFloats(mel.Output(mel_signature, "mel"),
                  base::span(mel_frames).subspan(cached * kMels))) {
    return false;
  }
  std::fill(mel_frames.begin() + (cached + new_frames) * kMels,
            mel_frames.end(), 0.f);
  // The next chunk reads the last frames of this one again.
  std::copy(mel_frames.end() - kPreCacheFrames * kMels, mel_frames.end(),
            mel_cache_.begin());
  const base::TimeDelta mel_time = timer.Elapsed();

  LitertGraph& pre = model_->pre();
  LitertGraph::Signature& pre_signature = first ? *pre_first_ : *pre_next_;
  std::vector<float> embeds(kFramesPerChunk * kHidden);
  int32_t embeds_len = 0;
  if (!WriteFloats(pre.Input(pre_signature, "mel"), mel_frames) ||
      !WriteInt(pre.Input(pre_signature, "length"),
                static_cast<int32_t>(cached + new_frames)) ||
      !pre.Run(pre_signature) ||
      !ReadFloats(pre.Output(pre_signature, "embeds"), embeds) ||
      !ReadInt(pre.Output(pre_signature, "embeds_len"), embeds_len)) {
    return false;
  }
  const base::TimeDelta pre_time = timer.Elapsed() - mel_time;

  // The conformer makes its masks from embeds_len and the cache length.
  ConformerBuffers& buffers = conformer_buffers_[chunk_index_ % 2];
  std::vector<float> enc(kFramesPerChunk * kEncoderDim);
  int32_t encoded_len = 0;
  if (!WriteFloats(&buffers.inputs[conformer_->input_index.at("embeds")],
                   embeds) ||
      !WriteInt(&buffers.inputs[conformer_->input_index.at("embeds_len")],
                embeds_len) ||
      !model_->conformer().Run(*conformer_, buffers.inputs, buffers.outputs) ||
      !ReadFloats(&buffers.outputs[conformer_->output_index.at("enc_proj")],
                  enc) ||
      !ReadInt(&buffers.outputs[conformer_->output_index.at("encoded_len")],
               encoded_len)) {
    return false;
  }
  const size_t decode_frames =
      std::min(static_cast<size_t>(std::max(encoded_len, 0)), kFramesPerChunk);
  const base::TimeDelta conformer_time = timer.Elapsed() - mel_time - pre_time;

  if (!Decode(enc, decode_frames)) {
    return false;
  }
  const base::TimeDelta decode_time =
      timer.Elapsed() - mel_time - pre_time - conformer_time;
  VLOG(1) << "NemotronLitert: chunk " << chunk_index_ << " frames "
          << decode_frames << " mel " << mel_time.InMicroseconds() / 1000.0
          << " ms, pre " << pre_time.InMicroseconds() / 1000.0
          << " ms, conformer " << conformer_time.InMicroseconds() / 1000.0
          << " ms, decode " << decode_time.InMicroseconds() / 1000.0
          << " ms, total " << timer.Elapsed().InMicroseconds() / 1000.0
          << " ms, tokens " << ids_.size();

  ++chunk_index_;
  // Drop the samples that no later chunk reads.
  const size_t next_start = ChunkStart(chunk_index_);
  if (next_start > buffer_start_) {
    const size_t drop = std::min(next_start - buffer_start_, samples_.size());
    samples_.erase(samples_.begin(), samples_.begin() + drop);
    buffer_start_ += drop;
  }
  return true;
}

bool NemotronLitertStream::Decode(base::span<const float> frames,
                                  size_t count) {
  LitertGraph& decoder = model_->decoder();
  litert::TensorBuffer* joint_dec = decoder.Input(*joint_, "dec_out");
  litert::TensorBuffer* joint_enc = decoder.Input(*joint_, "enc_frame");
  litert::TensorBuffer* logits_buffer = decoder.Output(*joint_, "logits");
  litert::TensorBuffer* token = decoder.Input(*predict_, "token");
  std::vector<float> logits(model_->vocab());
  const int blank = model_->blank();
  for (size_t f = 0; f < count; ++f) {
    const base::span<const float> frame =
        frames.subspan(f * kEncoderDim, kEncoderDim);
    for (int symbol = 0; symbol < kMaxSymbolsPerFrame; ++symbol) {
      if (!WriteFloats(joint_dec, dec_out_) || !WriteFloats(joint_enc, frame) ||
          !decoder.Run(*joint_) || !ReadFloats(logits_buffer, logits)) {
        return false;
      }
      const int best = static_cast<int>(
          std::max_element(logits.begin(), logits.end()) - logits.begin());
      if (best == blank) {
        break;
      }
      ids_.push_back(best);
      const int32_t id = best;
      if (!token ||
          !token->Write<int32_t>(litert::Span<const int32_t>(&id, 1)) ||
          !WriteFloats(decoder.Input(*predict_, "h"), h_) ||
          !WriteFloats(decoder.Input(*predict_, "c"), c_) ||
          !decoder.Run(*predict_) ||
          !ReadFloats(decoder.Output(*predict_, "dec_out"), dec_out_) ||
          !ReadFloats(decoder.Output(*predict_, "h_out"), h_) ||
          !ReadFloats(decoder.Output(*predict_, "c_out"), c_)) {
        return false;
      }
    }
  }
  return true;
}

std::string NemotronLitertStream::Transcript() const {
  std::string text;
  for (int id : ids_) {
    const std::string& piece = model_->pieces()[static_cast<size_t>(id)];
    if (IsTagPiece(piece)) {
      // Keep the words on both sides apart.
      text += kWordBoundary;
      continue;
    }
    text += piece;
  }
  base::ReplaceSubstringsAfterOffset(&text, 0, kWordBoundary, " ");
  // A tag piece can leave two spaces in a row.
  return base::CollapseWhitespaceASCII(
      text, /*trim_sequences_with_line_breaks=*/false);
}

}  // namespace speech_recognition
