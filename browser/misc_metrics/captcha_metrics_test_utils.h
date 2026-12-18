/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_MISC_METRICS_CAPTCHA_METRICS_TEST_UTILS_H_
#define BRAVE_BROWSER_MISC_METRICS_CAPTCHA_METRICS_TEST_UTILS_H_

#include <string>
#include <string_view>

#include "brave/browser/misc_metrics/captcha_rate_metrics.h"

class PrefService;
class Profile;

namespace base {
class DictValue;
}  // namespace base

namespace misc_metrics {

// Interactive-rate configs under test. Add a value to
// CaptchaInteractiveRateConfig, teach
// LoadCaptchaInteractiveRateTestConfiguration() how to apply it, map it in
// CaptchaInteractiveRateHistogramName(), and the parameterized tests run for
// the new config.

// Config bits: 0 is the required value and 1 is a deviation.
inline constexpr int kCaptchaConfigIncognitoBit = 1 << 0;
inline constexpr int kCaptchaConfigVpnBit = 1 << 1;
inline constexpr int kCaptchaConfigFingerprintBit = 1 << 2;
inline constexpr int kCaptchaConfigAdBlockBit = 1 << 3;

std::string CaptchaInteractiveRateTestConfigName(
    CaptchaInteractiveRateConfig config);

const char* CaptchaInteractiveRateHistogramName(
    CaptchaInteractiveRateConfig config);

// Applies |config| to |profile|, or to its incognito profile when
// |kCaptchaConfigIncognitoBit| is set. |configuration_bits| uses 0 for the
// config's required value and 1 for a deviation from that value. Returns the
// profile that recording and matching checks should use.
Profile* LoadCaptchaInteractiveRateTestConfiguration(
    Profile* profile,
    CaptchaInteractiveRateConfig config,
    int configuration_bits = 0);

const base::DictValue* GetCaptchaInteractiveRateCounts(
    const PrefService& local_state,
    CaptchaInteractiveRateConfig config);

int GetCaptchaInteractiveRateCount(const PrefService& local_state,
                                   CaptchaInteractiveRateConfig config,
                                   std::string_view key);

}  // namespace misc_metrics

#endif  // BRAVE_BROWSER_MISC_METRICS_CAPTCHA_METRICS_TEST_UTILS_H_
