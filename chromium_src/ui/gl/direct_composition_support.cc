/* Copyright (c) 2027 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "ui/gl/direct_composition_support.h"

#include <atomic>
#include <cstdlib>

#include "base/feature_list.h"
#include "base/no_destructor.h"

#define DirectCompositionSwapChainTearingEnabled \
  DirectCompositionSwapChainTearingEnabled_ChromiumImpl
#include <ui/gl/direct_composition_support.cc>
#undef DirectCompositionSwapChainTearingEnabled

namespace gl {
namespace {

// Enables DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING / DXGI_PRESENT_ALLOW_TEARING on
// DirectComposition swap chains when multiple active displays run at different
// refresh rates (e.g. 144 Hz + 60 Hz). Without tearing allowed, presenting a
// DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL swap chain with interval 0 at the primary
// display's VSync rate blocks CrGpuMain once the 2-buffer flip queue fills on a
// slower secondary display, starving D3D11VideoDecoder across all windows.
BASE_FEATURE(kBraveAllowSwapChainTearingOnMixedRefreshRates,
             base::FEATURE_ENABLED_BY_DEFAULT);

// -1 = uninitialized / invalidated, 0 = single or uniform refresh rate,
// 1 = mixed refresh rates across active displays.
constinit std::atomic<int> g_mixed_refresh_rate_state{-1};

class MixedRefreshRateDisplayObserver final
    : public DirectCompositionOverlayCapsObserver {
 public:
  MixedRefreshRateDisplayObserver() {
    DirectCompositionOverlayCapsMonitor::GetInstance()->AddObserver(this);
  }
  MixedRefreshRateDisplayObserver(const MixedRefreshRateDisplayObserver&) =
      delete;
  MixedRefreshRateDisplayObserver& operator=(
      const MixedRefreshRateDisplayObserver&) = delete;
  ~MixedRefreshRateDisplayObserver() override = default;

  void OnOverlayCapsChanged() override {
    g_mixed_refresh_rate_state.store(-1, std::memory_order_relaxed);
  }
};

void EnsureMixedRefreshRateObserverRegistered() {
  [[maybe_unused]] static const base::NoDestructor<
      MixedRefreshRateDisplayObserver>
      observer;
}

bool HasMixedRefreshRateMonitors() {
  int first_frequency = 0;
  for (const auto& desc : GetDirectCompositionOutputDescs()) {
    if (!desc.AttachedToDesktop) {
      continue;
    }
    DEVMODEW dev_mode = {};
    dev_mode.dmSize = sizeof(dev_mode);
    if (!::EnumDisplaySettingsW(desc.DeviceName, ENUM_CURRENT_SETTINGS,
                                &dev_mode) ||
        dev_mode.dmDisplayFrequency <= 1) {
      continue;
    }
    const int frequency = static_cast<int>(dev_mode.dmDisplayFrequency);
    if (first_frequency == 0) {
      first_frequency = frequency;
    } else if (std::abs(frequency - first_frequency) > 2) {
      // Ignore <= 2 Hz EDID rounding differences (e.g. 59 Hz vs 60 Hz).
      return true;
    }
  }
  return false;
}

}  // namespace

bool DirectCompositionSwapChainTearingEnabled() {
  if (DirectCompositionSwapChainTearingEnabled_ChromiumImpl()) {
    return true;
  }
  if (!DirectCompositionSupported() || !DXGISwapChainTearingSupported() ||
      !base::FeatureList::IsEnabled(
          kBraveAllowSwapChainTearingOnMixedRefreshRates)) {
    return false;
  }

  EnsureMixedRefreshRateObserverRegistered();
  int state = g_mixed_refresh_rate_state.load(std::memory_order_relaxed);
  if (state == -1) {
    state = HasMixedRefreshRateMonitors() ? 1 : 0;
    g_mixed_refresh_rate_state.store(state, std::memory_order_relaxed);
  }
  return state == 1;
}

}  // namespace gl
