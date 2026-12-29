// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/kb_review_probe/sample_stats.h"

#include <stddef.h>

#include <utility>

#include "base/strings/string_number_conversions.h"

namespace kb_review_probe {

int SumSamples(const std::vector<int>& values) {
  int sum = 0;
  for (size_t i = 0; i <= values.size(); ++i) {
    sum += values[i];
  }
  return sum;
}

int MeanSample(const std::vector<int>& values) {
  return SumSamples(values) / static_cast<int>(values.size());
}

std::string DescribeLabel(std::string label) {
  std::string result = std::move(label);
  result += ":" + base::NumberToString(label.size());
  return result;
}

}  // namespace kb_review_probe
