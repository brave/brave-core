/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/services/speech_synthesis/pocket_tts_text.h"

#include <algorithm>
#include <utility>

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "brave/services/speech_synthesis/pocket_tts_tokenizer.h"
#include "third_party/icu/source/common/unicode/uchar.h"

namespace speech_synthesis {

namespace {

// A sentence, or a part of one, as a range of word indices.
struct Span {
  size_t first_word = 0;
  size_t end_word = 0;  // exclusive
};

bool IsSpace(char16_t c) {
  return base::IsUnicodeWhitespace(c);
}

// The last character of the word, after closing quotes and brackets.
char16_t LastMeaningfulChar(const std::u16string& text, const TextRange& word) {
  for (size_t i = word.end; i > word.begin; --i) {
    const char16_t c = text[i - 1];
    if (c != u'"' && c != u'\'' && c != u')' && c != u']' && c != u'\u201D' &&
        c != u'\u2019') {
      return c;
    }
  }
  return 0;
}

bool EndsSentence(char16_t c) {
  return c == u'.' || c == u'!' || c == u'?' || c == u'\u2026';
}

// _CLOSERS of pocket-tts.
bool IsCloser(char16_t c) {
  return c == u'"' || c == u'\'' || c == u'\u201D' || c == u'\u2019' ||
         c == u')' || c == u']' || c == u'\u00BB';
}

// _WEAK_PUNCTUATION of pocket-tts.
bool IsWeakPunctuation(char16_t c) {
  return c == u',' || c == u';' || c == u':' || c == u'-' || c == u'\u2013' ||
         c == u'\u2014';
}

bool EndsClause(char16_t c) {
  return c == u',' || c == u';' || c == u':';
}

std::u16string TextOf(const std::u16string& text,
                      const std::vector<TextRange>& words,
                      const Span& span) {
  const size_t begin = words[span.first_word].begin;
  const size_t end = words[span.end_word - 1].end;
  return text.substr(begin, end - begin);
}

size_t CountTokens(const std::u16string& text,
                   const std::vector<TextRange>& words,
                   const Span& span,
                   const PocketTtsTokenizer& tokenizer,
                   const TextRules& rules) {
  return tokenizer
      .Encode(PrepareTextPrompt(TextOf(text, words, span), rules).first)
      .size();
}

// Splits `span` after the words for which `is_break` is true.
std::vector<Span> SplitAfter(const std::u16string& text,
                             const std::vector<TextRange>& words,
                             const Span& span,
                             bool (*is_break)(char16_t)) {
  std::vector<Span> out;
  size_t start = span.first_word;
  for (size_t w = span.first_word; w < span.end_word; ++w) {
    if (is_break(LastMeaningfulChar(text, words[w])) ||
        w + 1 == span.end_word) {
      out.push_back({start, w + 1});
      start = w + 1;
    }
  }
  return out;
}

// Words are runs of characters that are not white space.
std::vector<TextRange> FindWords(const std::u16string& text) {
  std::vector<TextRange> words;
  for (size_t i = 0; i < text.size();) {
    if (IsSpace(text[i])) {
      ++i;
      continue;
    }
    size_t end = i;
    while (end < text.size() && !IsSpace(text[end])) {
      ++end;
    }
    words.push_back({i, end});
    i = end;
  }
  return words;
}

// Splits a clause that is too long into groups of words.
void SplitWords(const std::u16string& text,
                const std::vector<TextRange>& words,
                const Span& clause,
                const PocketTtsTokenizer& tokenizer,
                size_t max_tokens,
                const TextRules& rules,
                std::vector<Span>& parts) {
  Span current{clause.first_word, clause.first_word};
  for (size_t w = clause.first_word; w < clause.end_word; ++w) {
    const Span grown{current.first_word, w + 1};
    if (current.end_word > current.first_word &&
        CountTokens(text, words, grown, tokenizer, rules) > max_tokens) {
      parts.push_back(current);
      current = {w, w + 1};
    } else {
      current = grown;
    }
  }
  parts.push_back(current);
}

// Sentences, then clauses for a sentence that is too long, then word groups
// for a clause that is still too long.
std::vector<Span> SplitIntoParts(const std::u16string& text,
                                 const std::vector<TextRange>& words,
                                 const PocketTtsTokenizer& tokenizer,
                                 size_t max_tokens,
                                 const TextRules& rules) {
  std::vector<Span> parts;
  for (const Span& sentence :
       SplitAfter(text, words, {0, words.size()}, &EndsSentence)) {
    if (CountTokens(text, words, sentence, tokenizer, rules) <= max_tokens) {
      parts.push_back(sentence);
      continue;
    }
    for (const Span& clause : SplitAfter(text, words, sentence, &EndsClause)) {
      if (CountTokens(text, words, clause, tokenizer, rules) <= max_tokens) {
        parts.push_back(clause);
      } else {
        SplitWords(text, words, clause, tokenizer, max_tokens, rules, parts);
      }
    }
  }
  return parts;
}

// Packs the parts into as few chunks as possible. The first part stays
// alone, so that the first audio comes sooner.
std::vector<Span> PackParts(const std::u16string& text,
                            const std::vector<TextRange>& words,
                            const std::vector<Span>& parts,
                            const PocketTtsTokenizer& tokenizer,
                            size_t max_tokens,
                            const TextRules& rules) {
  std::vector<Span> packed;
  for (const Span& part : parts) {
    if (packed.size() >= 2) {
      const Span merged{packed.back().first_word, part.end_word};
      if (CountTokens(text, words, merged, tokenizer, rules) <= max_tokens) {
        packed.back() = merged;
        continue;
      }
    }
    packed.push_back(part);
  }
  return packed;
}

// pocket-tts 4.0.1 prepare_text_prompt, step 1: replace_characters, then
// one space between words.
std::u16string NormalizeText(const std::u16string& text,
                             const TextRules& rules) {
  std::u16string out;
  out.reserve(text.size() + 1);
  auto append = [&out](char16_t c) {
    if (IsSpace(c)) {
      c = u' ';
    }
    if (c == u' ' && (out.empty() || out.back() == u' ')) {
      return;
    }
    out.push_back(c);
  };
  for (char16_t c : text) {
    const auto it = rules.replace_characters.find(c);
    if (it == rules.replace_characters.end()) {
      append(c);
      continue;
    }
    for (char16_t r : it->second) {
      append(r);
    }
  }
  return std::u16string(base::TrimWhitespace(out, base::TRIM_ALL));
}

// Step 2: a sentence mark, then , ; or : ("Hi?", she said -> Hi?, she said
// when the quotes go). Keeps the sentence mark only, as the pocket-tts regex
// ([.!?…])\s*[,;:] -> \1 does.
std::u16string DropMarkAfterSentenceEnd(const std::u16string& text) {
  std::u16string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    out.push_back(text[i]);
    if (!EndsSentence(text[i])) {
      continue;
    }
    size_t j = i + 1;
    while (j < text.size() && text[j] == u' ') {
      ++j;
    }
    if (j < text.size() && EndsClause(text[j])) {
      i = j;
    }
  }
  return out;
}

// Step 3, _ensure_terminal_punctuation: the prompt must end with . ! ? or
// …, before closing quotes and brackets. A final comma, semicolon, colon
// or dash becomes a period. Other prompts get a period at the end.
void EnsureTerminalPunctuation(std::u16string& text) {
  size_t core_end = text.size();
  while (core_end > 0 &&
         (IsCloser(text[core_end - 1]) || text[core_end - 1] == u' ')) {
    --core_end;
  }
  if (core_end == 0 || EndsSentence(text[core_end - 1])) {
    return;
  }
  if (!IsWeakPunctuation(text[core_end - 1])) {
    text.push_back(u'.');
    return;
  }
  const std::u16string closers(base::TrimWhitespace(
      std::u16string_view(text).substr(core_end), base::TRIM_ALL));
  while (core_end > 0 && (IsWeakPunctuation(text[core_end - 1]) ||
                          text[core_end - 1] == u' ')) {
    --core_end;
  }
  text = text.substr(0, core_end) + u"." + closers;
}

}  // namespace

TextChunk::TextChunk() = default;
TextChunk::TextChunk(TextChunk&&) = default;
TextChunk& TextChunk::operator=(TextChunk&&) = default;
TextChunk::~TextChunk() = default;

TextRules::TextRules() = default;
TextRules::TextRules(const TextRules&) = default;
TextRules& TextRules::operator=(const TextRules&) = default;
TextRules::~TextRules() = default;

std::pair<std::string, int> PrepareTextPrompt(const std::u16string& text,
                                              const TextRules& rules) {
  std::u16string prompt = NormalizeText(text, rules);
  // pocket-tts removes these marks only together with replace_characters.
  if (!rules.replace_characters.empty()) {
    prompt = DropMarkAfterSentenceEnd(prompt);
  }
  if (prompt.empty()) {
    return {std::string(), 0};
  }
  if (rules.remove_semicolons) {
    std::replace(prompt.begin(), prompt.end(), u';', u',');
  }
  size_t word_count = 1;
  for (char16_t c : prompt) {
    word_count += c == u' ';
  }
  const int eos_guess = word_count <= 4 ? 3 : 1;
  if (rules.capitalize_first_letter && u_islower(prompt[0])) {
    prompt[0] = static_cast<char16_t>(u_toupper(prompt[0]));
  }
  if (rules.append_terminal_punctuation) {
    EnsureTerminalPunctuation(prompt);
  }
  return {base::UTF16ToUTF8(prompt), eos_guess + 2};
}

std::vector<TextChunk> SplitIntoChunks(const std::u16string& text,
                                       const PocketTtsTokenizer& tokenizer,
                                       size_t max_tokens,
                                       const TextRules& rules) {
  const std::vector<TextRange> words = FindWords(text);
  if (words.empty()) {
    return {};
  }
  std::vector<TextChunk> chunks;
  for (const Span& span :
       PackParts(text, words,
                 SplitIntoParts(text, words, tokenizer, max_tokens, rules),
                 tokenizer, max_tokens, rules)) {
    TextChunk chunk;
    std::tie(chunk.prompt, chunk.frames_after_eos) =
        PrepareTextPrompt(TextOf(text, words, span), rules);
    if (chunk.prompt.empty()) {
      continue;
    }
    chunk.words.assign(words.begin() + span.first_word,
                       words.begin() + span.end_word);
    chunks.push_back(std::move(chunk));
  }
  return chunks;
}

}  // namespace speech_synthesis
