/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/services/speech_synthesis/pocket_tts_text.h"

#include <string>
#include <utility>

#include "testing/gtest/include/gtest/gtest.h"

namespace speech_synthesis {

// The expected prompts are the output of pocket-tts 4.0.1
// prepare_text_prompt with the English config (replace_characters ’ and ‘,
// no space padding, no semicolon removal). The second value is its frames
// after EOS guess plus 2, as generate_audio_stream uses it.

TEST(PocketTtsTextTest, ReplacesCurlyQuotesAndSpaces) {
  EXPECT_EQ(PrepareTextPrompt(u"it\u2019s a \u2018test\u2019"),
            std::make_pair(std::string("It's a 'test'."), 5));
  // Tabs, new lines and no-break spaces are one space each. The words are
  // counted after this: 7 words give the guess for long prompts.
  EXPECT_EQ(
      PrepareTextPrompt(u"  Tabs\tand\nnew\u00A0lines  here and more  "),
      std::make_pair(std::string("Tabs and new lines here and more."), 3));
}

TEST(PocketTtsTextTest, DropsClauseMarkAfterSentenceMark) {
  EXPECT_EQ(PrepareTextPrompt(u"Wait! , then go"),
            std::make_pair(std::string("Wait! then go."), 5));
  // A quote between the marks keeps both.
  EXPECT_EQ(PrepareTextPrompt(u"\"Hi?\", she said"),
            std::make_pair(std::string("\"Hi?\", she said."), 5));
}

TEST(PocketTtsTextTest, EndsWithSentenceMark) {
  // A sentence mark before closing quotes stays as it is.
  EXPECT_EQ(PrepareTextPrompt(u"Really?\u201D"),
            std::make_pair(std::string("Really?\u201D"), 5));
  EXPECT_EQ(PrepareTextPrompt(u"Done\u2026"),
            std::make_pair(std::string("Done\u2026"), 5));
  // A final comma, semicolon or dash becomes a period, before the closers.
  EXPECT_EQ(PrepareTextPrompt(u"A list: one, two,"),
            std::make_pair(std::string("A list: one, two."), 5));
  EXPECT_EQ(PrepareTextPrompt(u"Ends with an em dash \u2014"),
            std::make_pair(std::string("Ends with an em dash."), 3));
  EXPECT_EQ(PrepareTextPrompt(u"Closing (bracket,)"),
            std::make_pair(std::string("Closing (bracket.)"), 5));
  // Other prompts get a period at the end, also after a quote.
  EXPECT_EQ(PrepareTextPrompt(u"He said \"hi\""),
            std::make_pair(std::string("He said \"hi\"."), 5));
}

TEST(PocketTtsTextTest, CapitalizesFirstLetter) {
  EXPECT_EQ(PrepareTextPrompt(u"\u00E9cole est ferm\u00E9e"),
            std::make_pair(std::string("\u00C9cole est ferm\u00E9e."), 5));
}

}  // namespace speech_synthesis
