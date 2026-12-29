// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/kb_review_probe/sample_stats.h"

#include "base/strings/string_number_conversions.h"

namespace kb_review_probe {

int SumSamples(base::span<const int> values) {
  int sum = 0;
  for (int value : values) {
    sum += value;
  }
  return sum;
}

std::optional<int> MeanSample(base::span<const int> values) {
  if (values.empty()) {
    return std::nullopt;
  }
  return SumSamples(values) / static_cast<int>(values.size());
}

std::string DescribeLabel(std::string label) {
  label += ":" + base::NumberToString(label.size());
  return label;
}

}  // namespace kb_review_probe
