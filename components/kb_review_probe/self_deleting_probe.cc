// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/kb_review_probe/self_deleting_probe.h"

#include <utility>

namespace kb_review_probe {

SelfDeletingProbe::SelfDeletingProbe(base::OnceClosure callback)
    : callback_(std::move(callback)) {}

SelfDeletingProbe::~SelfDeletingProbe() = default;

void SelfDeletingProbe::Run() {
  std::move(callback_).Run();
  delete this;
}

void StartProbe(base::OnceClosure callback) {
  (new SelfDeletingProbe(std::move(callback)))->Run();
}

}  // namespace kb_review_probe
