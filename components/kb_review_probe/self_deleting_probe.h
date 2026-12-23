// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_KB_REVIEW_PROBE_SELF_DELETING_PROBE_H_
#define BRAVE_COMPONENTS_KB_REVIEW_PROBE_SELF_DELETING_PROBE_H_

#include "base/functional/callback.h"

namespace kb_review_probe {

// Runs `callback` once and then frees itself.
class SelfDeletingProbe {
 public:
  explicit SelfDeletingProbe(base::OnceClosure callback);
  ~SelfDeletingProbe();

  SelfDeletingProbe(const SelfDeletingProbe&) = delete;
  SelfDeletingProbe& operator=(const SelfDeletingProbe&) = delete;

  void Run();

 private:
  base::OnceClosure callback_;
};

// Identifies a probe run.
class ProbeId {
 public:
  explicit ProbeId(int value) : value_(value) {}

  int value() const { return value_; }

 private:
  int value_;
};

void StartProbe(base::OnceClosure callback);

}  // namespace kb_review_probe

#endif  // BRAVE_COMPONENTS_KB_REVIEW_PROBE_SELF_DELETING_PROBE_H_
