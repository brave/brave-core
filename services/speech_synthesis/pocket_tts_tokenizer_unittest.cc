/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/services/speech_synthesis/pocket_tts_tokenizer.h"

#include <memory>
#include <string>

#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/sentencepiece/src/src/sentencepiece_model.pb.h"

namespace speech_synthesis {
namespace {

using ::testing::ElementsAre;
using Piece = sentencepiece::ModelProto::SentencePiece;

// A unigram model with the settings of the PocketTTS tokenizers: the identity
// normalizer, a dummy prefix and U+2581 for spaces. Its pieces are <unk> (0),
// "\u2581world" (1) and "\u2581hello" (2).
std::string SerializedTestModel() {
  sentencepiece::ModelProto model;
  model.mutable_trainer_spec()->set_model_type(
      sentencepiece::TrainerSpec::UNIGRAM);
  model.mutable_normalizer_spec()->set_name("identity");
  model.mutable_normalizer_spec()->set_add_dummy_prefix(true);
  model.mutable_normalizer_spec()->set_escape_whitespaces(true);
  Piece* unknown = model.add_pieces();
  unknown->set_piece("<unk>");
  unknown->set_type(Piece::UNKNOWN);
  for (const char* text : {"\u2581world", "\u2581hello"}) {
    Piece* piece = model.add_pieces();
    piece->set_piece(text);
    piece->set_score(-1);
  }
  return model.SerializeAsString();
}

TEST(PocketTtsTokenizerTest, EncodesWithTheModelPieces) {
  std::unique_ptr<PocketTtsTokenizer> tokenizer =
      PocketTtsTokenizer::Create(SerializedTestModel());
  ASSERT_TRUE(tokenizer);

  EXPECT_THAT(tokenizer->Encode("hello world"), ElementsAre(2, 1));
}

TEST(PocketTtsTokenizerTest, RejectsInvalidModel) {
  EXPECT_FALSE(PocketTtsTokenizer::Create("not a SentencePiece model"));
}

}  // namespace
}  // namespace speech_synthesis
