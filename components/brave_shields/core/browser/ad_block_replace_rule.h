// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_BROWSER_AD_BLOCK_REPLACE_RULE_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_BROWSER_AD_BLOCK_REPLACE_RULE_H_

#include <string>

namespace adblock {

// A parsed `$replace=/pattern/replacement/flags` option.
//
// This is a stand-in for the `ReplaceRule` struct of the Rust FFI (lib.rs),
// with the same fields, until the Rust adblock engine supports `$replace`.
// Remove this header and use the FFI type then.
struct ReplaceRule {
  std::string pattern;
  std::string replacement;
  std::string flags;
};

}  // namespace adblock

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_BROWSER_AD_BLOCK_REPLACE_RULE_H_
