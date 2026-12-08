/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_SERVICES_SPEECH_SYNTHESIS_POCKET_TTS_TEXT_H_
#define BRAVE_SERVICES_SPEECH_SYNTHESIS_POCKET_TTS_TEXT_H_

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/flat_map.h"

namespace speech_synthesis {

class PocketTtsTokenizer;

// A range of UTF-16 code units in the request text. `end` is exclusive.
struct TextRange {
  size_t begin = 0;
  size_t end = 0;
};

// The text rules of a language: the prepare_text_prompt options of the
// pocket-tts config. The default is English.
struct TextRules {
  TextRules();
  TextRules(const TextRules&);
  TextRules& operator=(const TextRules&);
  ~TextRules();

  // A character and its replacement. An empty replacement deletes it.
  base::flat_map<char16_t, std::u16string> replace_characters = {
      {u'\u2019', u"'"},
      {u'\u2018', u"'"}};
  bool remove_semicolons = false;
  bool capitalize_first_letter = true;
  bool append_terminal_punctuation = true;
};

// The text of one model run. PocketTTS takes at most about 50 tokens at a
// time, like the reference pocket_tts package.
struct TextChunk {
  TextChunk();
  TextChunk(TextChunk&&);
  TextChunk& operator=(TextChunk&&);
  ~TextChunk();

  // The prepared prompt for the model, UTF-8.
  std::string prompt;
  // Frames to keep after the EOS logit first goes over the threshold.
  int frames_after_eos = 0;
  // The words of the chunk, in the request text.
  std::vector<TextRange> words;
};

// Splits `text` at sentence ends, then at , ; and : and then at words, so
// that each chunk has at most `max_tokens` tokens. Packs the sentences into
// as few chunks as possible. The first chunk is the first sentence only, so
// that the first audio comes sooner.
std::vector<TextChunk> SplitIntoChunks(const std::u16string& text,
                                       const PocketTtsTokenizer& tokenizer,
                                       size_t max_tokens,
                                       const TextRules& rules = TextRules());

// Port of pocket_tts prepare_text_prompt: `rules.replace_characters`, one
// line, `,` for `;` with `rules.remove_semicolons`, the first letter in upper
// case, and a sentence mark at the end. Returns the prompt and the number of
// frames to keep after EOS.
std::pair<std::string, int> PrepareTextPrompt(
    const std::u16string& text,
    const TextRules& rules = TextRules());

}  // namespace speech_synthesis

#endif  // BRAVE_SERVICES_SPEECH_SYNTHESIS_POCKET_TTS_TEXT_H_
