/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_SERVICES_SPEECH_SYNTHESIS_POCKET_TTS_TOKENIZER_H_
#define BRAVE_SERVICES_SPEECH_SYNTHESIS_POCKET_TTS_TOKENIZER_H_

#include <memory>
#include <string_view>
#include <vector>

namespace sentencepiece {
class SentencePieceProcessor;
}  // namespace sentencepiece

namespace speech_synthesis {

// Encodes text with the SentencePiece model of a PocketTTS language
// (tokenizer.model, from the Kyutai checkpoint).
class PocketTtsTokenizer {
 public:
  // Returns null if `model` is not a serialized SentencePiece model.
  static std::unique_ptr<PocketTtsTokenizer> Create(std::string_view model);

  PocketTtsTokenizer(const PocketTtsTokenizer&) = delete;
  PocketTtsTokenizer& operator=(const PocketTtsTokenizer&) = delete;
  ~PocketTtsTokenizer();

  // The token ids of `utf8_text`. Empty if SentencePiece cannot encode it.
  std::vector<int> Encode(std::string_view utf8_text) const;

 private:
  explicit PocketTtsTokenizer(
      std::unique_ptr<sentencepiece::SentencePieceProcessor> processor);

  std::unique_ptr<sentencepiece::SentencePieceProcessor> processor_;
};

}  // namespace speech_synthesis

#endif  // BRAVE_SERVICES_SPEECH_SYNTHESIS_POCKET_TTS_TOKENIZER_H_
