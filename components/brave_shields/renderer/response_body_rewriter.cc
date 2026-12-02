/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/renderer/response_body_rewriter.h"

#include <stdint.h>

#include <iterator>
#include <string>

#include "base/json/json_reader.h"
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
                  const std::string& pattern_utf8,
                  const std::string& flags_ascii,
                  const std::string& replacement_utf8,
                  v8::Local<v8::String>& subject) {
  int flags = v8::RegExp::kNone;
  for (char c : flags_ascii) {
    switch (c) {
      case 'g':
        flags |= v8::RegExp::kGlobal;
        break;
      case 'i':
        flags |= v8::RegExp::kIgnoreCase;
        break;
      case 'm':
        flags |= v8::RegExp::kMultiline;
        break;
      case 's':
        flags |= v8::RegExp::kDotAll;
        break;
      case 'u':
        flags |= v8::RegExp::kUnicode;
        break;
      case 'y':
        flags |= v8::RegExp::kSticky;
        break;
      default:
        return false;
    }
  }

  v8::Local<v8::String> pattern;
  v8::Local<v8::String> replacement;
  if (!v8::String::NewFromUtf8(isolate, pattern_utf8.c_str())
           .ToLocal(&pattern) ||
      !v8::String::NewFromUtf8(isolate, replacement_utf8.c_str())
           .ToLocal(&replacement)) {
    return false;
  }

  v8::Local<v8::RegExp> regexp;
  if (!v8::RegExp::NewWithBacktrackLimit(context, pattern,
                                         static_cast<v8::RegExp::Flags>(flags),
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

  v8::Local<v8::Value> args[] = {subject, replacement};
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
  if (!v8::String::NewFromOneByte(
           isolate, reinterpret_cast<const uint8_t*>(text.data()),
           v8::NewStringType::kNormal, static_cast<int>(text.size()))
           .ToLocal(&subject)) {
    return std::nullopt;
  }

  for (const base::Value& rule_value : rules) {
    const base::DictValue* rule = rule_value.GetIfDict();
    if (!rule) {
      continue;
    }
    const std::string* pattern = rule->FindString("pattern");
    const std::string* replacement = rule->FindString("replacement");
    const std::string* flags = rule->FindString("flags");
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

  if (!subject->ContainsOnlyOneByte()) {
    return std::nullopt;
  }
  std::string output(static_cast<size_t>(subject->Length()), '\0');
  subject->WriteOneByte(isolate, 0, subject->Length(),
                        reinterpret_cast<uint8_t*>(output.data()));
  return output;
}

}  // namespace

std::optional<std::string> RewriteResponseBody(std::string_view rules_json,
                                               std::string_view body) {
  std::optional<base::DictValue> config =
      base::JSONReader::ReadDict(rules_json, base::JSON_PARSE_RFC);
  if (!config) {
    return std::nullopt;
  }
  const base::ListValue* rules = config->FindList("rules");
  if (!rules) {
    return std::nullopt;
  }
  return RunRules(*rules, body);
}

}  // namespace brave_shields
