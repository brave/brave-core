// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The built-in TranslateKit engine: the ABI of
// components/on_device_translation/service/translate_kit_structs.h, as
// test/mock_translate_kit_lib.cc there implements it for tests. It is linked
// into the browser, and Chromium's TranslateKitClient gets the functions from
// GetBuiltInFunction() instead of dlsym(). It runs
// Firefox Translations models (Marian) converted to TFLite by
// make_language_pack.py. A language pack holds one model per direction:
// <pack>/<source>-<target>/{encoder,decoder_init,decoder}.tflite and
// {source,target}.spm.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/compiler_specific.h"
#include "base/containers/adapters.h"
#include "base/containers/span.h"
#include "base/logging.h"
#include "base/memory/ptr_util.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "brave/components/translate/translate_kit/built_in.h"
#include "components/on_device_translation/service/proto/translate_kit_api.pb.h"
#include "components/on_device_translation/service/translate_kit_structs.h"
#include "third_party/icu/source/common/unicode/brkiter.h"
#include "third_party/icu/source/common/unicode/locid.h"
#include "third_party/icu/source/common/unicode/utext.h"
#include "third_party/sentencepiece/src/src/sentencepiece.pb.h"
#include "third_party/sentencepiece/src/src/sentencepiece_processor.h"
#include "third_party/tflite/src/tensorflow/lite/interpreter.h"
#include "third_party/tflite/src/tensorflow/lite/interpreter_builder.h"
#include "third_party/tflite/src/tensorflow/lite/kernels/builtin_op_kernels.h"
#include "third_party/tflite/src/tensorflow/lite/model_builder.h"
#include "third_party/tflite/src/tensorflow/lite/mutable_op_resolver.h"

using chrome::on_device_translation::TranslateKitLanguagePackageConfig;

namespace {

// Chromium requires at least kTranslationAPILibraryMinimumVersion.
constexpr char kVersion[] = "2026.12.15.0";

// Marian ends the source and the translation with </s>.
constexpr int kEosId = 0;
// Longer sentences go in parts, as in Firefox (max-length-break).
constexpr size_t kMaxSourceTokens = 128;
// A translation is at most this many times longer than its source, in
// tokens (Marian's max-length-factor).
constexpr size_t kMaxLengthFactor = 3;
// More threads are slower: the matrices of one step are small.
constexpr int kNumThreads = 1;

// Decoder tensors, in the order make_language_pack.py exports them.
// decoder_init: source mask, source states -> what the steps share.
// decoder: token, what the steps share, layer states (one SSRU cell per
// layer), position -> logits, layer states, position, alignment.
enum DecoderInput { kTokenId, kFirstShared };
enum DecoderOutput { kLogits, kFirstLayerNewState };

// Set by InitializeStorageBackend(). The sandbox allows no other file access.
struct StorageBackend {
  OpenForReadOnlyMemoryMapFn open;
  DeleteReadOnlyMemoryRegionFn close;
  ReadOnlyMemoryRegionDataFn data;
  ReadOnlyMemoryRegionLengthFn length;
  std::uintptr_t user_data;
} g_storage;

class MappedFile {
 public:
  DISABLE_CFI_DLSYM static std::unique_ptr<MappedFile> Open(
      std::string_view path) {
    const std::uintptr_t region =
        g_storage.open(path.data(), path.size(), g_storage.user_data);
    if (!region) {
      LOG(ERROR) << "Cannot open " << path;
      return nullptr;
    }
    return base::WrapUnique(new MappedFile(region));
  }

  DISABLE_CFI_DLSYM ~MappedFile() {
    g_storage.close(region_, g_storage.user_data);
  }

  DISABLE_CFI_DLSYM std::string_view bytes() const {
    // SAFETY: The storage backend maps `length` bytes at `data`.
    return UNSAFE_BUFFERS(std::string_view(
        static_cast<const char*>(g_storage.data(region_, g_storage.user_data)),
        g_storage.length(region_, g_storage.user_data)));
  }

 private:
  explicit MappedFile(std::uintptr_t region) : region_(region) {}

  const std::uintptr_t region_;
};

std::vector<int> Dims(const TfLiteTensor* tensor) {
  // SAFETY: TfLiteIntArray holds `size` dims.
  const auto dims = UNSAFE_BUFFERS(
      base::span(tensor->dims->data, static_cast<size_t>(tensor->dims->size)));
  return {dims.begin(), dims.end()};
}

template <typename T>
base::span<T> TensorData(TfLiteTensor* tensor) {
  // SAFETY: TFLite allocates `bytes` for the tensor data.
  return UNSAFE_BUFFERS(base::span(reinterpret_cast<T*>(tensor->data.raw),
                                   tensor->bytes / sizeof(T)));
}

namespace ops = tflite::ops::builtin;

// The ops make_language_pack.py models use.
class OpResolver : public tflite::MutableOpResolver {
 public:
  OpResolver() {
    AddBuiltin(tflite::BuiltinOperator_ADD, ops::Register_ADD());
    AddBuiltin(tflite::BuiltinOperator_BATCH_MATMUL,
               ops::Register_BATCH_MATMUL());
    AddBuiltin(tflite::BuiltinOperator_CAST, ops::Register_CAST());
    AddBuiltin(tflite::BuiltinOperator_CONCATENATION,
               ops::Register_CONCATENATION());
    AddBuiltin(tflite::BuiltinOperator_COS, ops::Register_COS());
    AddBuiltin(tflite::BuiltinOperator_EXPAND_DIMS,
               ops::Register_EXPAND_DIMS());
    AddBuiltin(tflite::BuiltinOperator_FLOOR_DIV, ops::Register_FLOOR_DIV());
    // Version 12: int8 weights, float math.
    AddBuiltin(tflite::BuiltinOperator_FULLY_CONNECTED,
               ops::Register_FULLY_CONNECTED(), 1, 12);
    AddBuiltin(tflite::BuiltinOperator_GATHER, ops::Register_GATHER());
    AddBuiltin(tflite::BuiltinOperator_LOGISTIC, ops::Register_LOGISTIC());
    AddBuiltin(tflite::BuiltinOperator_MEAN, ops::Register_MEAN());
    AddBuiltin(tflite::BuiltinOperator_MUL, ops::Register_MUL());
    AddBuiltin(tflite::BuiltinOperator_RANGE, ops::Register_RANGE());
    AddBuiltin(tflite::BuiltinOperator_RELU, ops::Register_RELU());
    AddBuiltin(tflite::BuiltinOperator_RESHAPE, ops::Register_RESHAPE());
    AddBuiltin(tflite::BuiltinOperator_RSQRT, ops::Register_RSQRT());
    AddBuiltin(tflite::BuiltinOperator_SHAPE, ops::Register_SHAPE());
    AddBuiltin(tflite::BuiltinOperator_SIN, ops::Register_SIN());
    AddBuiltin(tflite::BuiltinOperator_SOFTMAX, ops::Register_SOFTMAX());
    AddBuiltin(tflite::BuiltinOperator_SQUARED_DIFFERENCE,
               ops::Register_SQUARED_DIFFERENCE());
    AddBuiltin(tflite::BuiltinOperator_STRIDED_SLICE,
               ops::Register_STRIDED_SLICE());
    AddBuiltin(tflite::BuiltinOperator_SUB, ops::Register_SUB());
    AddBuiltin(tflite::BuiltinOperator_SUM, ops::Register_SUM());
    AddBuiltin(tflite::BuiltinOperator_TRANSPOSE, ops::Register_TRANSPOSE());
  }
};

// One TFLite model. The interpreter reads the mapped file in place.
struct Model {
  bool Load(const std::string& path) {
    file = MappedFile::Open(path);
    if (!file) {
      return false;
    }
    model = tflite::FlatBufferModel::VerifyAndBuildFromBuffer(
        file->bytes().data(), file->bytes().size());
    if (!model) {
      return false;
    }
    OpResolver resolver;
    tflite::InterpreterBuilder builder(*model, resolver);
    builder.SetNumThreads(kNumThreads);
    return builder(&interpreter) == kTfLiteOk;
  }

  TfLiteTensor* input(size_t i) { return interpreter->input_tensor(i); }
  TfLiteTensor* output(size_t i) { return interpreter->output_tensor(i); }

  std::unique_ptr<MappedFile> file;
  std::unique_ptr<tflite::FlatBufferModel> model;
  std::unique_ptr<tflite::Interpreter> interpreter;
};

bool LoadSentencePiece(const std::string& path,
                       sentencepiece::SentencePieceProcessor& processor) {
  const auto file = MappedFile::Open(path);
  return file && processor.LoadFromSerializedProto(file->bytes()).ok();
}

// A piece of a translation, and the byte of the source it is aligned to.
struct Piece {
  std::string_view text;
  size_t source;
};

constexpr size_t kNone = std::numeric_limits<size_t>::max();

// Letters and digits, any non-ASCII byte included.
bool IsWordByte(char c) {
  return base::IsAsciiAlphaNumeric(c) || static_cast<unsigned char>(c) >= 0x80;
}

bool IsSpace(std::string_view text) {
  return text.find_first_not_of(base::kWhitespaceASCII) ==
         std::string_view::npos;
}

// Inline markup: <N>...</N> and <N/> with a number N, as
// mozilla_translate_adapter.js writes it. The rest is plain text. The tags go
// back around the translation of what they wrapped, by the alignment, as
// Firefox's engine does it.
class Markup {
 public:
  struct Tag {
    int number;
    bool closing;
    bool empty;
    size_t length;
  };

  // <N>, </N> or <N/> at the start of `input`.
  static std::optional<Tag> ReadTag(std::string_view input) {
    if (!input.starts_with('<')) {
      return std::nullopt;
    }
    const size_t end = input.find('>');
    if (end == std::string_view::npos) {
      return std::nullopt;
    }
    std::string_view number = input.substr(1, end - 1);
    Tag tag{.closing = number.starts_with('/'),
            .empty = number.ends_with('/'),
            .length = end + 1};
    number = number.substr(
        tag.closing, number.size() - tag.closing - (tag.empty && !tag.closing));
    if (tag.closing && tag.empty) {
      return std::nullopt;
    }
    if (number.empty() ||
        !std::ranges::all_of(number, base::IsAsciiDigit<char>) ||
        !base::StringToInt(number, &tag.number)) {
      return std::nullopt;
    }
    return tag;
  }

  // Malformed markup is plain text.
  explicit Markup(std::string_view input) {
    if (!Parse(input)) {
      *this = Markup();
      text_ = input;
      tags_at_.assign(input.size(), 0);
    }
  }

  // The source without markup.
  const std::string& text() const { return text_; }

  // Returns nullopt if an element with text would get none of the
  // translation: merge() would keep its original text.
  std::optional<std::string> Apply(const std::vector<Piece>& pieces) const {
    // Each element spans the pieces from the first to the last one aligned
    // into it. A piece inside a word goes with the piece before it, and
    // whitespace does not count.
    std::vector<std::pair<size_t, size_t>> spans(elements_.size(), {kNone, 0});
    size_t source = 0;
    for (size_t i = 0; i < pieces.size(); ++i) {
      const std::string_view text = pieces[i].text;
      if (IsSpace(text)) {
        continue;
      }
      if (i == 0 || !IsWordByte(text.front()) || pieces[i - 1].text.empty() ||
          !IsWordByte(pieces[i - 1].text.back())) {
        source = pieces[i].source;
      }
      if (std::ranges::none_of(text, IsWordByte)) {
        const auto punctuation = PunctuationSource(source);
        if (!punctuation) {
          continue;
        }
        source = *punctuation;
      }
      for (size_t element : paths_[tags_at_[source]]) {
        spans[element].first = std::min(spans[element].first, i);
        spans[element].second = std::max(spans[element].second, i + 1);
      }
    }
    // Spans nest: inside the parent's, and not over earlier siblings'.
    for (size_t element = 0; element < elements_.size(); ++element) {
      auto& [begin, end] = spans[element];
      const size_t parent = elements_[element].parent;
      if (begin != kNone && parent != kNone) {
        begin = std::max(begin, spans[parent].first);
        end = std::min(end, spans[parent].second);
      }
      for (size_t sibling = 0; sibling < element && begin < end; ++sibling) {
        const auto [sibling_begin, sibling_end] = spans[sibling];
        if (elements_[sibling].parent != parent || sibling_begin == kNone ||
            sibling_end <= begin || end <= sibling_begin) {
          continue;
        }
        if (begin < sibling_begin) {
          end = sibling_begin;
        } else {
          begin = sibling_end;
        }
      }
      if (begin == kNone || begin >= end) {
        if (elements_[element].has_text) {
          return std::nullopt;
        }
        begin = kNone;
      }
    }

    // Empty elements and voids stay in their source parent, before the first
    // piece that follows them in the source, or at the end of the parent.
    // Reversed, so that an element's body is ready when it is placed.
    std::map<std::pair<size_t, size_t>, std::string> inserts;
    std::vector<std::string> bodies(elements_.size());
    for (const Item& item : base::Reversed(items_)) {
      std::string tag;
      if (item.element == kNone) {
        tag = base::StrCat({"<", base::NumberToString(item.number), "/>"});
      } else if (spans[item.element].first == kNone) {
        tag =
            base::StrCat({"<", Number(item.element), ">", bodies[item.element],
                          "</", Number(item.element), ">"});
      } else {
        continue;
      }
      if (item.parent != kNone && spans[item.parent].first == kNone) {
        bodies[item.parent].insert(0, tag);
      } else {
        inserts[{item.parent, Slot(item, spans, pieces)}].insert(0, tag);
      }
    }
    const auto insert = [&](std::string& out, size_t parent, size_t slot) {
      if (const auto it = inserts.find({parent, slot}); it != inserts.end()) {
        out += it->second;
        inserts.erase(it);
      }
    };

    std::string out;
    std::vector<size_t> open;
    for (size_t i = 0; i <= pieces.size(); ++i) {
      // Elements around piece i, outermost first: parents come first.
      std::vector<size_t> wanted;
      for (size_t element = 0; element < elements_.size(); ++element) {
        if (spans[element].first <= i && i < spans[element].second) {
          wanted.push_back(element);
        }
      }
      const size_t common =
          std::ranges::mismatch(open, wanted).in1 - open.begin();
      for (; open.size() > common; open.pop_back()) {
        insert(out, open.back(), i);
        base::StrAppend(&out, {"</", Number(open.back()), ">"});
      }
      if (i == pieces.size()) {
        insert(out, kNone, i);
        break;
      }
      // Leading whitespace stays out of the elements that open here.
      const std::string_view text = pieces[i].text;
      const size_t space =
          std::min(text.find_first_not_of(base::kWhitespaceASCII), text.size());
      out.append(text.substr(0, space));
      insert(out, open.empty() ? kNone : open.back(), i);
      for (size_t k = common; k < wanted.size(); ++k) {
        open.push_back(wanted[k]);
        base::StrAppend(&out, {"<", Number(wanted[k]), ">"});
        insert(out, wanted[k], i);
      }
      out.append(text.substr(space));
    }
    // Nothing may be dropped.
    if (!inserts.empty()) {
      return std::nullopt;
    }
    return out;
  }

 private:
  struct Element {
    int number;
    size_t parent;
    bool has_text;
  };

  // An element or a void in the source order, with where it is in `text_`.
  struct Item {
    size_t parent;
    size_t offset;
    // The index in `elements_`, or kNone for <number/>.
    size_t element;
    int number;
  };

  Markup() = default;

  // The piece before which `item` goes among the pieces of its parent
  // (pieces.size() for the top level): the first one from the source offset
  // on, else the end of the parent. Not inside a child of the parent.
  size_t Slot(const Item& item,
              const std::vector<std::pair<size_t, size_t>>& spans,
              const std::vector<Piece>& pieces) const {
    size_t begin = 0;
    size_t end = pieces.size();
    if (item.parent != kNone) {
      std::tie(begin, end) = spans[item.parent];
    }
    size_t slot = end;
    for (size_t i = begin; i < end; ++i) {
      if (IsSpace(pieces[i].text)) {
        continue;
      }
      // The source may point at the whitespace before the word.
      const size_t source = std::min(
          text_.find_first_not_of(base::kWhitespaceASCII, pieces[i].source),
          text_.size());
      if (source >= item.offset) {
        slot = i;
        break;
      }
    }
    for (size_t child = 0; child < elements_.size(); ++child) {
      const auto [child_begin, child_end] = spans[child];
      if (elements_[child].parent == item.parent && child_begin != kNone &&
          child_begin < slot && slot < child_end) {
        slot = child_begin;
      }
    }
    return slot;
  }

  std::string Number(size_t element) const {
    return base::NumberToString(elements_[element].number);
  }

  // Punctuation goes with the source punctuation next to the word it is
  // aligned to: the period of "<a>Africa</a>." stays out of the link. Without
  // such, it does not count for the spans.
  std::optional<size_t> PunctuationSource(size_t source) const {
    const auto is_punctuation = [&](size_t i) {
      return !IsWordByte(text_[i]) && !base::IsAsciiWhitespace(text_[i]);
    };
    if (is_punctuation(source)) {
      return source;
    }
    size_t after = source;
    while (after < text_.size() && IsWordByte(text_[after])) {
      ++after;
    }
    after = text_.find_first_not_of(base::kWhitespaceASCII, after);
    if (after != std::string::npos && is_punctuation(after)) {
      return after;
    }
    size_t before = source;
    while (before > 0 && IsWordByte(text_[before - 1])) {
      --before;
    }
    while (before > 0 && base::IsAsciiWhitespace(text_[before - 1])) {
      --before;
    }
    if (before > 0 && is_punctuation(before - 1)) {
      return before - 1;
    }
    return std::nullopt;
  }

  bool Parse(std::string_view input) {
    // Open elements, outermost first.
    std::vector<size_t> path;
    for (size_t i = 0; i < input.size();) {
      const auto tag = ReadTag(input.substr(i));
      if (!tag) {
        if (!base::IsAsciiWhitespace(input[i])) {
          for (size_t element : path) {
            elements_[element].has_text = true;
          }
        }
        text_.push_back(input[i++]);
        tags_at_.push_back(paths_.size() - 1);
        continue;
      }
      i += tag->length;
      if (tag->empty) {
        items_.push_back({path.empty() ? kNone : path.back(), text_.size(),
                          kNone, tag->number});
        continue;
      }
      if (!tag->closing) {
        elements_.push_back(
            {tag->number, path.empty() ? kNone : path.back(), false});
        items_.push_back({elements_.back().parent, text_.size(),
                          elements_.size() - 1, tag->number});
        path.push_back(elements_.size() - 1);
      } else if (!path.empty() &&
                 elements_[path.back()].number == tag->number) {
        path.pop_back();
      } else {
        return false;
      }
      paths_.push_back(path);
    }
    return path.empty();
  }

  std::string text_;
  // Per byte of `text_`: the index in `paths_` of the elements around it.
  std::vector<size_t> tags_at_;
  std::vector<std::vector<size_t>> paths_ = {{}};
  // <N>, in order.
  std::vector<Element> elements_;
  // <N> and <N/>, in order.
  std::vector<Item> items_;
};

// Translates one direction of a language pack: greedy decoding, one
// sentence at a time.
class Translator {
 public:
  static std::unique_ptr<Translator> Create(std::string_view dir,
                                            const std::string& source_lang) {
    auto translator = base::WrapUnique(new Translator());
    // ICU's sentence rules, not thread-safe: the translator is used from one
    // sequence. Without them, every line is a sentence.
    UErrorCode status = U_ZERO_ERROR;
    translator->sentences_.reset(icu::BreakIterator::createSentenceInstance(
        icu::Locale(source_lang.c_str()), status));
    if (U_FAILURE(status)) {
      translator->sentences_.reset();
    }
    const auto path = [&](std::string_view name) {
      return base::StrCat({dir, "/", name});
    };
    if (!translator->encoder_.Load(path("encoder.tflite")) ||
        !translator->decoder_init_.Load(path("decoder_init.tflite")) ||
        !translator->decoder_.Load(path("decoder.tflite")) ||
        !LoadSentencePiece(path("source.spm"), translator->source_spm_) ||
        !LoadSentencePiece(path("target.spm"), translator->target_spm_)) {
      LOG(ERROR) << "Cannot load the model in " << dir;
      return nullptr;
    }
    return translator;
  }

  std::optional<std::string> Translate(std::string_view input) {
    const Markup markup(input);
    std::vector<std::unique_ptr<std::string>> translations;
    std::vector<Piece> pieces;
    if (!TranslateText(markup.text(), translations, pieces)) {
      return std::nullopt;
    }
    if (auto result = markup.Apply(pieces)) {
      return result;
    }
    // An element would lose its text: translate the text between tags one by
    // one instead.
    std::string result;
    for (size_t i = 0; i < input.size();) {
      if (const auto tag = Markup::ReadTag(input.substr(i))) {
        result.append(input.substr(i, tag->length));
        i += tag->length;
        continue;
      }
      const size_t end = std::min(input.find('<', i + 1), input.size());
      pieces.clear();
      if (!TranslateText(input.substr(i, end - i), translations, pieces)) {
        return std::nullopt;
      }
      for (const Piece& piece : pieces) {
        result.append(piece.text);
      }
      i = end;
    }
    return result;
  }

 private:
  Translator() = default;

  // Appends the pieces of the translation of `text`, sentence by sentence;
  // the whitespace between them stays as is. `translations` owns the
  // translated text.
  bool TranslateText(std::string_view text,
                     std::vector<std::unique_ptr<std::string>>& translations,
                     std::vector<Piece>& pieces) {
    // The boundaries of a UText over UTF-8 are byte offsets.
    UErrorCode status = U_ZERO_ERROR;
    UText utext = UTEXT_INITIALIZER;
    utext_openUTF8(&utext, text.data(), text.size(), &status);
    if (sentences_ && U_SUCCESS(status)) {
      sentences_->setText(&utext, status);
    }
    const bool has_boundaries = sentences_ && U_SUCCESS(status);
    const bool result =
        TranslateSentences(text, has_boundaries, translations, pieces);
    utext_close(&utext);
    return result;
  }

  // The end of the sentence at `start` (not whitespace), without the
  // whitespace that ends it.
  size_t SentenceEnd(std::string_view text, size_t start, bool has_boundaries) {
    size_t end = text.find('\n', start);
    if (has_boundaries) {
      const int32_t boundary = sentences_->following(start);
      end = boundary == icu::BreakIterator::DONE
                ? text.size()
                : std::min<size_t>(boundary, text.size());
    }
    if (end == std::string_view::npos) {
      end = text.size();
    }
    return text.find_last_not_of(base::kWhitespaceASCII, end - 1) + 1;
  }

  bool TranslateSentences(
      std::string_view text,
      bool has_boundaries,
      std::vector<std::unique_ptr<std::string>>& translations,
      std::vector<Piece>& pieces) {
    size_t pos = 0;
    size_t sentence_end = 0;
    while (pos < text.size()) {
      const size_t start = std::min(
          text.find_first_not_of(base::kWhitespaceASCII, pos), text.size());
      if (start > pos) {
        pieces.push_back({text.substr(pos, start - pos), pos});
      }
      if (start == text.size()) {
        break;
      }
      if (start >= sentence_end) {
        sentence_end = SentenceEnd(text, start, has_boundaries);
      }
      translations.push_back(std::make_unique<std::string>());
      const auto translated =
          TranslateSentence(text.substr(start, sentence_end - start), start,
                            *translations.back(), pieces);
      if (!translated) {
        return false;
      }
      pos = start + *translated;
    }
    return true;
  }

  // Appends the pieces of the translation, which goes to `translation`.
  // `offset` is where `sentence` starts in the source. Returns how much of
  // `sentence` it translated: at most kMaxSourceTokens.
  std::optional<size_t> TranslateSentence(std::string_view sentence,
                                          size_t offset,
                                          std::string& translation,
                                          std::vector<Piece>& pieces) {
    sentencepiece::SentencePieceText source;
    if (!source_spm_.Encode(sentence, &source).ok()) {
      return std::nullopt;
    }
    std::vector<int> ids;
    // Where each token ends in the source, for the alignment.
    std::vector<size_t> ends;
    size_t translated = sentence.size();
    for (const auto& piece : source.pieces()) {
      if (ids.size() + 1 >= kMaxSourceTokens && piece.begin() > 0) {
        translated = piece.begin();
        break;
      }
      ids.push_back(piece.id());
      ends.push_back(std::max(piece.end(), piece.begin() + 1));
    }
    ids.push_back(kEosId);
    ends.push_back(translated);
    const int length = base::checked_cast<int>(ids.size());

    tflite::Interpreter& encoder = *encoder_.interpreter;
    if (encoder.ResizeInputTensor(encoder.inputs()[0], {1, length}) ||
        encoder.ResizeInputTensor(encoder.inputs()[1], {1, length}) ||
        encoder.AllocateTensors()) {
      return std::nullopt;
    }
    std::ranges::copy(ids, TensorData<int32_t>(encoder_.input(0)).begin());
    std::ranges::fill(TensorData<int32_t>(encoder_.input(1)), 1);
    if (encoder.Invoke()) {
      return std::nullopt;
    }
    TfLiteTensor* source_states = encoder_.output(0);

    // What the steps share, e.g. the cross-attention keys and values.
    tflite::Interpreter& init = *decoder_init_.interpreter;
    if (init.ResizeInputTensor(init.inputs()[0], {1, length}) ||
        init.ResizeInputTensor(init.inputs()[1], Dims(source_states)) ||
        init.AllocateTensors()) {
      return std::nullopt;
    }
    std::ranges::fill(TensorData<int32_t>(decoder_init_.input(0)), 1);
    std::ranges::copy(TensorData<float>(source_states),
                      TensorData<float>(decoder_init_.input(1)).begin());
    if (init.Invoke()) {
      return std::nullopt;
    }
    const size_t shared = init.outputs().size();

    tflite::Interpreter& decoder = *decoder_.interpreter;
    const size_t first_layer_state = kFirstShared + shared;
    const size_t layers = decoder.inputs().size() - first_layer_state - 1;
    const size_t position = first_layer_state + layers;
    const size_t alignment = decoder.outputs().size() - 1;
    for (size_t i = 0; i < shared; ++i) {
      if (decoder.ResizeInputTensor(decoder.inputs()[kFirstShared + i],
                                    Dims(decoder_init_.output(i)))) {
        return std::nullopt;
      }
    }
    if (decoder.AllocateTensors()) {
      return std::nullopt;
    }
    for (size_t i = 0; i < shared; ++i) {
      std::ranges::copy(
          TensorData<char>(decoder_init_.output(i)),
          TensorData<char>(decoder_.input(kFirstShared + i)).begin());
    }
    for (size_t i = first_layer_state; i <= position; ++i) {
      std::ranges::fill(TensorData<float>(decoder_.input(i)), 0.f);
    }

    // The first input is <pad>, the token after the vocabulary.
    int token = target_spm_.GetPieceSize();
    std::vector<int> output;
    // The last source byte of the token each output token is aligned to.
    std::vector<size_t> aligned;
    for (size_t step = 0; step < kMaxLengthFactor * ids.size(); ++step) {
      TensorData<int32_t>(decoder_.input(kTokenId))[0] = token;
      TensorData<float>(decoder_.input(position))[0] = static_cast<float>(step);
      if (decoder.Invoke()) {
        return std::nullopt;
      }
      const auto logits = TensorData<float>(decoder_.output(kLogits));
      token =
          static_cast<int>(std::ranges::max_element(logits) - logits.begin());
      if (token == kEosId) {
        break;
      }
      output.push_back(token);
      const auto weights = TensorData<float>(decoder_.output(alignment));
      aligned.push_back(
          offset + ends[std::ranges::max_element(weights) - weights.begin()] -
          1);
      for (size_t i = 0; i < layers; ++i) {
        std::ranges::copy(
            TensorData<float>(decoder_.output(kFirstLayerNewState + i)),
            TensorData<float>(decoder_.input(first_layer_state + i)).begin());
      }
    }

    sentencepiece::SentencePieceText target;
    if (!target_spm_.Decode(output, &target).ok()) {
      return std::nullopt;
    }
    translation = target.text();
    // Text between pieces goes with the next piece, the rest with the last.
    size_t begin = 0;
    for (int i = 0; i < target.pieces_size(); ++i) {
      const size_t end = i + 1 == target.pieces_size() ? translation.size()
                                                       : target.pieces(i).end();
      if (end > begin) {
        pieces.push_back(
            {std::string_view(translation).substr(begin, end - begin),
             aligned[std::min<size_t>(i, aligned.size() - 1)]});
        begin = end;
      }
    }
    return translated;
  }

  std::unique_ptr<icu::BreakIterator> sentences_;
  Model encoder_;
  Model decoder_init_;
  Model decoder_;
  sentencepiece::SentencePieceProcessor source_spm_;
  sentencepiece::SentencePieceProcessor target_spm_;
};

}  // namespace

namespace brave_translate {

bool GetTranslateKitVersion(TranslateKitVersion* version) {
  CHECK(version);
  CHECK(version->buffer);
  CHECK_GE(version->buffer_size, sizeof(kVersion));
  // SAFETY: Checked above that `buffer` fits kVersion.
  UNSAFE_BUFFERS(std::memcpy(version->buffer, kVersion, sizeof(kVersion)));
  version->buffer_size = sizeof(kVersion) - 1;
  return true;
}

void InitializeStorageBackend(
    FileExistsFn,
    OpenForReadOnlyMemoryMapFn open_for_read_only_memory_map,
    DeleteReadOnlyMemoryRegionFn delete_read_only_memory_region,
    ReadOnlyMemoryRegionDataFn read_only_memory_region_data,
    ReadOnlyMemoryRegionLengthFn read_only_memory_region_length,
    std::uintptr_t user_data) {
  g_storage = {open_for_read_only_memory_map, delete_read_only_memory_region,
               read_only_memory_region_data, read_only_memory_region_length,
               user_data};
}

uintptr_t CreateTranslateKit() {
  return reinterpret_cast<uintptr_t>(new TranslateKitLanguagePackageConfig());
}

void DeleteTranslateKit(uintptr_t kit_ptr) {
  delete reinterpret_cast<TranslateKitLanguagePackageConfig*>(kit_ptr);
}

bool TranslateKitSetLanguagePackages(uintptr_t kit_ptr,
                                     TranslateKitSetLanguagePackagesArgs args) {
  return reinterpret_cast<TranslateKitLanguagePackageConfig*>(kit_ptr)
      ->ParseFromArray(args.package_config, args.package_config_size);
}

uintptr_t TranslateKitCreateTranslator(uintptr_t kit_ptr,
                                       TranslateKitLanguage source_lang,
                                       TranslateKitLanguage target_lang) {
  const std::string_view source(source_lang.language_code,
                                source_lang.language_code_size);
  const std::string_view target(target_lang.language_code,
                                target_lang.language_code_size);
  // A pack translates both ways between its two languages.
  for (const auto& package :
       reinterpret_cast<TranslateKitLanguagePackageConfig*>(kit_ptr)
           ->packages()) {
    if ((package.language1() == source && package.language2() == target) ||
        (package.language1() == target && package.language2() == source)) {
      return reinterpret_cast<uintptr_t>(
          Translator::Create(
              base::StrCat({package.package_path(), "/", source, "-", target}),
              std::string(source))
              .release());
    }
  }
  return 0;
}

void DeleteTranslator(uintptr_t translator_ptr) {
  delete reinterpret_cast<Translator*>(translator_ptr);
}

typedef void (*TranslateCallbackFn)(TranslateKitOutputText, std::uintptr_t);
DISABLE_CFI_DLSYM bool TranslatorTranslate(uintptr_t translator_ptr,
                                           TranslateKitInputText input,
                                           TranslateCallbackFn callback,
                                           std::uintptr_t user_data) {
  const auto output = reinterpret_cast<Translator*>(translator_ptr)
                          ->Translate(std::string_view(input.input_text,
                                                       input.input_text_size));
  if (!output) {
    return false;
  }
  callback(TranslateKitOutputText(output->data(), output->size()), user_data);
  return true;
}

void* GetBuiltInFunction(std::string_view name) {
  // The ABI names, as TranslateKitClient looks them up in a library.
  // TranslateKitSplitSentences is optional and not provided: the client then
  // translates a text as one chunk.
  static const std::pair<std::string_view, void*> kFunctions[] = {
      {"GetTranslateKitVersion",
       reinterpret_cast<void*>(&GetTranslateKitVersion)},
      {"InitializeStorageBackend",
       reinterpret_cast<void*>(&InitializeStorageBackend)},
      {"CreateTranslateKit", reinterpret_cast<void*>(&CreateTranslateKit)},
      {"DeleteTranslateKit", reinterpret_cast<void*>(&DeleteTranslateKit)},
      {"TranslateKitSetLanguagePackages",
       reinterpret_cast<void*>(&TranslateKitSetLanguagePackages)},
      {"TranslateKitCreateTranslator",
       reinterpret_cast<void*>(&TranslateKitCreateTranslator)},
      {"DeleteTranslator", reinterpret_cast<void*>(&DeleteTranslator)},
      {"TranslatorTranslate", reinterpret_cast<void*>(&TranslatorTranslate)},
  };
  for (const auto& [function_name, function] : kFunctions) {
    if (function_name == name) {
      return function;
    }
  }
  return nullptr;
}

}  // namespace brave_translate
