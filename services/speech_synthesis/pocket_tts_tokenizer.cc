/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/services/speech_synthesis/pocket_tts_tokenizer.h"

#include <utility>

#include "base/logging.h"
#include "base/memory/ptr_util.h"
#include "third_party/sentencepiece/src/src/sentencepiece_processor.h"

namespace speech_synthesis {

// static
std::unique_ptr<PocketTtsTokenizer> PocketTtsTokenizer::Create(
    std::string_view model) {
  auto processor = std::make_unique<sentencepiece::SentencePieceProcessor>();
  if (!processor->LoadFromSerializedProto(model).ok()) {
    return nullptr;
  }
  return base::WrapUnique(new PocketTtsTokenizer(std::move(processor)));
}

PocketTtsTokenizer::PocketTtsTokenizer(
    std::unique_ptr<sentencepiece::SentencePieceProcessor> processor)
    : processor_(std::move(processor)) {}

PocketTtsTokenizer::~PocketTtsTokenizer() = default;

std::vector<int> PocketTtsTokenizer::Encode(std::string_view utf8_text) const {
  std::vector<int> ids;
  if (!processor_->Encode(utf8_text, &ids).ok()) {
    LOG(ERROR) << "PocketTTS: SentencePiece cannot encode the text";
    return {};
  }
  return ids;
}

}  // namespace speech_synthesis
