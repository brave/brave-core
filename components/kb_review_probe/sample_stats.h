// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_KB_REVIEW_PROBE_SAMPLE_STATS_H_
#define BRAVE_COMPONENTS_KB_REVIEW_PROBE_SAMPLE_STATS_H_

#include <string>
#include <vector>

namespace kb_review_probe {

// The sum of `values`.
int SumSamples(const std::vector<int>& values);

// The mean of `values`, or 0 when there are none.
int MeanSample(const std::vector<int>& values);

// `label` followed by its own length, e.g. "abc:3".
std::string DescribeLabel(std::string label);

}  // namespace kb_review_probe

#endif  // BRAVE_COMPONENTS_KB_REVIEW_PROBE_SAMPLE_STATS_H_
