// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/services/passage_embeddings/litert_model_runner.h"

#include <type_traits>
#include <utility>

#include "base/containers/extend.h"
#include "base/logging.h"
#include "base/memory/ptr_util.h"
#include "third_party/dawn/include/dawn/native/DawnNative.h"
#include "third_party/litert/buildflags.h"
#include "third_party/litert/src/litert/cc/litert_element_type.h"
#include "third_party/litert/src/litert/cc/litert_environment_options.h"
#include "third_party/litert/src/litert/cc/litert_layout.h"
#include "third_party/litert/src/litert/cc/litert_options.h"
#include "third_party/litert/src/litert/cc/litert_ranked_tensor_type.h"
#include "third_party/litert/src/litert/cc/litert_tensor_buffer.h"
#include "third_party/litert/src/litert/cc/options/litert_cpu_options.h"
#include "third_party/litert/src/litert/cc/options/litert_gpu_options.h"

#if BUILDFLAG(BUILD_LITERT_WITH_ML_DRIFT)
#include "third_party/litert/src/litert/c/internal/litert_accelerator_def.h"

// Defined by //third_party/litert:ml_drift_webgpu_accelerator.
extern "C" const LiteRtAcceleratorDef LiteRtAcceleratorImpl;
#endif  // BUILDFLAG(BUILD_LITERT_WITH_ML_DRIFT)

namespace passage_embeddings {

LitertModelRunner::LitertModelRunner() = default;

LitertModelRunner::~LitertModelRunner() = default;

// static
std::unique_ptr<LitertModelRunner> LitertModelRunner::Create(
    base::span<const uint8_t> tflite_model,
    int num_threads,
    Accelerator accelerator) {
  auto runner = base::WrapUnique(new LitertModelRunner());
  runner->owned_model_.assign(tflite_model.begin(), tflite_model.end());
  if (!runner->InitWithFallback(runner->owned_model_, num_threads,
                                accelerator)) {
    return nullptr;
  }
  return runner;
}

// static
std::unique_ptr<LitertModelRunner> LitertModelRunner::CreateFromFile(
    base::File& model_file,
    int num_threads,
    Accelerator accelerator) {
  if (!model_file.IsValid()) {
    return nullptr;
  }
  auto runner = base::WrapUnique(new LitertModelRunner());
  // Duplicate because the caller keeps ownership of `model_file`; the mapping
  // needs a descriptor of its own for as long as the runner lives.
  if (!runner->mapped_model_.Initialize(model_file.Duplicate())) {
    return nullptr;
  }
  if (!runner->InitWithFallback(runner->mapped_model_.bytes(), num_threads,
                                accelerator)) {
    return nullptr;
  }
  return runner;
}

bool LitertModelRunner::InitWithFallback(base::span<const uint8_t> tflite_model,
                                         int num_threads,
                                         Accelerator accelerator) {
  if (Init(tflite_model, num_threads, accelerator)) {
    return true;
  }
  if (accelerator == Accelerator::kCpu) {
    return false;
  }
  LOG(WARNING) << "LiteRT runner: GPU unavailable, falling back to the CPU";
  // Free the GPU attempt before compiling again.
  model_.reset();
  environment_.reset();
  return Init(tflite_model, num_threads, Accelerator::kCpu);
}

bool LitertModelRunner::Init(base::span<const uint8_t> tflite_model,
                             int num_threads,
                             Accelerator accelerator) {
#if !BUILDFLAG(BUILD_LITERT_WITH_ML_DRIFT)
  if (accelerator == Accelerator::kGpu) {
    return false;
  }
#endif
  std::vector<litert::EnvironmentOptions::Option> env_options;
#if BUILDFLAG(BUILD_LITERT_WITH_ML_DRIFT)
  if (accelerator == Accelerator::kGpu) {
    // Hand LiteRT the statically linked accelerator and Dawn's in-process proc
    // table, so it loads neither an accelerator nor Dawn from disk.
    env_options.emplace_back(
        litert::EnvironmentOptions::Tag::kSystemGpuAcceleratorHandle,
        static_cast<const void*>(&LiteRtAcceleratorImpl));
    env_options.emplace_back(
        litert::EnvironmentOptions::Tag::kWebGpuProcs,
        reinterpret_cast<int64_t>(&dawn::native::GetProcs()));
  }
#endif  // BUILDFLAG(BUILD_LITERT_WITH_ML_DRIFT)
  auto environment = litert::Environment::Create(litert::EnvironmentOptions(
      litert::Span<const litert::EnvironmentOptions::Option>(
          env_options.data(), env_options.size())));
  if (!environment) {
    LOG(ERROR) << "LiteRT runner: cannot create environment: "
               << environment.Error().Message();
    return false;
  }
  environment_ = std::move(*environment);

  auto compile_options = litert::Options::Create();
  if (!compile_options) {
    return false;
  }
  litert::HwAcceleratorSet accelerators(litert::HwAccelerators::kCpu);
  if (accelerator == Accelerator::kGpu) {
    // The CPU stays in the set for any op the GPU cannot run.
    accelerators |= litert::HwAccelerators::kGpu;
    auto gpu_options = compile_options->GetGpuOptions();
    if (!gpu_options) {
      LOG(WARNING) << "LiteRT runner: cannot create GPU options: "
                   << gpu_options.Error().Message();
      return false;
    }
    // EmbeddingGemma's mixed-precision export emits all zeros on the GPU unless
    // its quantized FC/Conv ops are consumed as-is and computed in fp32.
    gpu_options->EnableAllowSrcQuantizedFcConvOps(true);
    if (!gpu_options->SetPrecision(litert::GpuOptions::Precision::kFp32)) {
      return false;
    }
  }
  compile_options->SetHardwareAccelerators(accelerators);

  // XNNPACK sizes its intra-op thread pool from this; LiteRT defaults to a
  // single thread when no CPU options are attached.
  auto cpu_options = compile_options->GetCpuOptions();
  if (!cpu_options) {
    LOG(ERROR) << "LiteRT runner: cannot create CPU options: "
               << cpu_options.Error().Message();
    return false;
  }
  if (!cpu_options->SetNumThreads(num_threads)) {
    LOG(ERROR) << "LiteRT runner: rejected num_threads=" << num_threads;
    return false;
  }

  auto model = litert::CompiledModel::Create(
      *environment_,
      litert::BufferRef<uint8_t>(tflite_model.data(), tflite_model.size()),
      *compile_options);
  if (!model) {
    LOG(ERROR) << "LiteRT runner: CompiledModel::Create failed: "
               << model.Error().Message();
    return false;
  }
  model_ = std::move(*model);
  if (accelerator == Accelerator::kGpu) {
    // With the CPU in the set, a model the GPU cannot take compiles fine and
    // runs on the CPU; report what it actually got.
    auto on_gpu = model_->IsNonCpuFullyAccelerated();
    if (!on_gpu || !*on_gpu) {
      return false;
    }
  }
  accelerator_ = accelerator;

  auto input_buffers = model_->CreateInputBuffers();
  if (!input_buffers || input_buffers->size() != 1) {
    return false;
  }
  auto input_type = (*input_buffers)[0].TensorType();
  if (!input_type) {
    return false;
  }
  // Every EmbeddingGemma export takes int32 token ids, and Write() memcpy's
  // after only a size check, so tokens written into a wider input would
  // silently be garbage. The model ships via the component updater,
  // independently of this binary, so reject a mismatched one here rather than
  // failing every request later.
  static_assert(std::is_same_v<int, int32_t>);
  if (input_type->ElementType() != litert::ElementType::Int32) {
    LOG(ERROR) << "LiteRT runner: model input is not int32";
    return false;
  }
  auto num_elements = input_type->Layout().NumElements();
  if (!num_elements) {
    return false;
  }
  input_window_size_ = *num_elements;
  return true;
}

std::optional<std::vector<float>> LitertModelRunner::Run(
    base::span<const int> tokens) {
  // Callers must lay `tokens` out for the model's input window; reject anything
  // else rather than writing a wrongly-sized buffer.
  if (tokens.size() != input_window_size_) {
    return std::nullopt;
  }

  // CreateInput/OutputBuffers hand back buffers already sized and typed for the
  // model (host or accelerator memory as the delegate requires); Write/Read
  // copy through them, so no manual allocation is needed.
  auto inputs = model_->CreateInputBuffers();
  auto outputs = model_->CreateOutputBuffers();
  if (!inputs || !outputs || inputs->size() != 1) {
    return std::nullopt;
  }

  // Init() verified the input is int32, so the tokens can be written as-is.
  if (!(*inputs)[0].Write<int>(
          litert::Span<const int>(tokens.data(), tokens.size()))) {
    return std::nullopt;
  }

  // Synchronous Run waits for accelerator completion internally.
  if (!model_->Run(*inputs, *outputs)) {
    return std::nullopt;
  }

  std::vector<float> embedding;
  for (litert::TensorBuffer& buf : *outputs) {
    auto type = buf.TensorType();
    if (!type || (*type).ElementType() != litert::ElementType::Float32) {
      continue;
    }
    auto packed = buf.PackedSize();
    if (!packed) {
      return std::nullopt;
    }
    std::vector<float> values(*packed / sizeof(float));
    if (!buf.Read<float>(litert::Span<float>(values.data(), values.size()))) {
      return std::nullopt;
    }
    base::Extend(embedding, values);
  }
  if (embedding.empty()) {
    return std::nullopt;
  }
  return embedding;
}

}  // namespace passage_embeddings
