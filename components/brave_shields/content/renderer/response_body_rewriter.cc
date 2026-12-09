/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/renderer/response_body_rewriter.h"

#include <stdint.h>

#include <optional>
#include <string>
#include <string_view>

#include "base/strings/string_util.h"
#include "base/values.h"
#include "v8/include/v8-context.h"
#include "v8/include/v8-exception.h"
#include "v8/include/v8-function.h"
#include "v8/include/v8-isolate.h"
#include "v8/include/v8-local-handle.h"
#include "v8/include/v8-microtask-queue.h"
#include "v8/include/v8-primitive.h"
#include "v8/include/v8-regexp.h"

namespace brave_shields {

namespace {

// A single rule's regex compiles to at most this many backtracking steps per
// RegExp::Exec() call, as a ReDoS mitigation.
constexpr uint32_t kBacktrackLimit = 1000000;

// Runs |subject|.replace(regexp, |replacement_utf8|) by calling V8's built-in
// RegExp.prototype[Symbol.replace] directly. Returns false if the pattern or
// flags are invalid, or if matching throws (e.g. hits the backtrack limit).
bool ApplyOneRule(v8::Isolate* isolate,
                  v8::Local<v8::Context> context,
                  std::string_view pattern,
                  std::string_view flags,
                  std::string_view replacement,
                  v8::Local<v8::String>& subject) {
  int flags_value = v8::RegExp::kNone;
  for (char c : flags) {
    switch (c) {
      case 'g':
        flags_value |= v8::RegExp::kGlobal;
        break;
      case 'i':
        flags_value |= v8::RegExp::kIgnoreCase;
        break;
      case 'm':
        flags_value |= v8::RegExp::kMultiline;
        break;
      case 's':
        flags_value |= v8::RegExp::kDotAll;
        break;
      case 'u':
        flags_value |= v8::RegExp::kUnicode;
        break;
      case 'y':
        flags_value |= v8::RegExp::kSticky;
        break;
      default:
        return false;
    }
  }

  v8::Local<v8::String> pattern_value;
  v8::Local<v8::String> replacement_value;
  if (!v8::String::NewFromUtf8(isolate, pattern.data(),
                               v8::NewStringType::kNormal,
                               static_cast<int>(pattern.size()))
           .ToLocal(&pattern_value) ||
      !v8::String::NewFromUtf8(isolate, replacement.data(),
                               v8::NewStringType::kNormal,
                               static_cast<int>(replacement.size()))
           .ToLocal(&replacement_value)) {
    return false;
  }

  v8::Local<v8::RegExp> regexp;
  if (!v8::RegExp::NewWithBacktrackLimit(
           context, pattern_value, static_cast<v8::RegExp::Flags>(flags_value),
           kBacktrackLimit)
           .ToLocal(&regexp)) {
    return false;
  }

  v8::Local<v8::Value> replace_fn_value;
  if (!regexp->Get(context, v8::Symbol::GetReplace(isolate))
           .ToLocal(&replace_fn_value) ||
      !replace_fn_value->IsFunction()) {
    return false;
  }

  v8::Local<v8::Value> args[] = {subject, replacement_value};
  v8::Local<v8::Value> result;
  if (!replace_fn_value.As<v8::Function>()
           ->Call(context, regexp, static_cast<int>(std::size(args)), args)
           .ToLocal(&result) ||
      !result->IsString()) {
    return false;
  }

  subject = result.As<v8::String>();
  return true;
}

// Applies |rules| to |text| in a throwaway V8 context of the current isolate.
std::optional<std::string> RunRules(const base::ListValue& rules,
                                    std::string_view text) {
  v8::Isolate* isolate = v8::Isolate::TryGetCurrent();
  if (!isolate) {
    return std::nullopt;
  }
  v8::Isolate::Scope isolate_scope(isolate);
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = v8::Context::New(isolate);
  v8::Context::Scope context_scope(context);
  v8::MicrotasksScope microtasks_scope(
      context, v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::TryCatch try_catch(isolate);

  v8::Local<v8::String> subject;
  if (!v8::String::NewFromUtf8(isolate, text.data(), v8::NewStringType::kNormal,
                               static_cast<int>(text.size()))
           .ToLocal(&subject)) {
    return std::nullopt;
  }

  for (const base::Value& rule_value : rules) {
    const base::DictValue* rule = rule_value.GetIfDict();
    if (!rule) {
      continue;
    }
    const auto pattern = rule->FindStr("pattern");
    const auto replacement = rule->FindStr("replacement");
    const auto flags = rule->FindStr("flags");
    if (!pattern || !replacement) {
      continue;
    }
    if (!ApplyOneRule(isolate, context, *pattern, flags ? *flags : "",
                      *replacement, subject)) {
      // A failed rule (e.g. backtrack limit exceeded) must not poison the next
      // one.
      try_catch.Reset();
    }
  }

  std::string output(subject->Utf8Length(isolate), '\0');
  output.resize(
      subject->WriteUtf8(isolate, output.data(), output.size(),
                         v8::String::WriteFlags::kReplaceInvalidUtf8));
  return output;
}

}  // namespace

std::optional<std::string> RewriteResponseBody(const base::ListValue& rules,
                                               std::string_view body) {
  if (!base::IsStringUTF8AllowingNoncharacters(body)) {
    return std::nullopt;
  }
  return RunRules(rules, body);
}

}  // namespace brave_shields
