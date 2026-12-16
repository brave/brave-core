// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/psst/core/browser/rule_data_reader.h"

#include <optional>

#include "base/files/file_util.h"
#include "base/files/safe_base_name.h"

namespace psst {

namespace {

const base::FilePath::CharType kScriptsDir[] = FILE_PATH_LITERAL("scripts");

bool IsSafePathComponent(const base::FilePath& path) {
  return path == path.BaseName() && base::SafeBaseName::Create(path);
}

std::optional<std::string> ReadFile(const base::FilePath& file_path) {
  std::string contents;
  if (bool success = base::ReadFileToString(file_path, &contents);
      !success || contents.empty()) {
    return std::nullopt;
  }
  return contents;
}

std::optional<std::string> ReadRuleScript(const base::FilePath& prefix,
                                           const std::string& rule_name,
                                           const base::FilePath& script_path) {
  const base::FilePath rule_name_path = base::FilePath::FromASCII(rule_name);
  if (!IsSafePathComponent(rule_name_path) ||
      !IsSafePathComponent(script_path)) {
    return std::nullopt;
  }
  return ReadFile(
      base::FilePath(prefix).Append(rule_name_path).Append(script_path));
}

}  // namespace

RuleDataReader::RuleDataReader(const base::FilePath& component_path)
    : prefix_(base::FilePath(component_path).Append(kScriptsDir)) {}

std::optional<std::string> RuleDataReader::ReadUserScript(
    const std::string& rule_name,
    const base::FilePath& user_script_path) const {
  return ReadRuleScript(prefix_, rule_name, user_script_path);
}

std::optional<std::string> RuleDataReader::ReadPolicyScript(
    const std::string& rule_name,
    const base::FilePath& policy_script_path) const {
  return ReadRuleScript(prefix_, rule_name, policy_script_path);
}

}  // namespace psst
