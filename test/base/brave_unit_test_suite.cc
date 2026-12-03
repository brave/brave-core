/* Copyright (c) 2018 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/test/base/brave_unit_test_suite.h"

#include "brave/common/resource_bundle_helper.h"
#include "brave/components/constants/brave_paths.h"
#include "build/build_config.h"
#include "build/config/linux/dbus/buildflags.h"
#include "chrome/install_static/product_install_details.h"
#include "chrome/test/base/chrome_unit_test_suite.h"
#include "testing/gtest/include/gtest/gtest.h"

#if BUILDFLAG(IS_LINUX) && BUILDFLAG(USE_DBUS)
#include "base/test/scoped_feature_list.h"
#endif

namespace {

#if BUILDFLAG(IS_LINUX) && BUILDFLAG(USE_DBUS)
// Stops unit tests from using the host's XDG GlobalShortcuts portal.
//
// Every TestingProfile creates ExtensionCommandsGlobalRegistry, whose
// destructor calls ui::GlobalAcceleratorListener::GetInstance(). On Linux,
// that creates a process-wide GlobalAcceleratorListenerLinux on the shared
// session bus. RenderViewHostTestHarness::TearDown() has already shut that bus
// down by then, so this recreates it. If the host has a session bus, the
// listener later keeps a raw_ptr to one of the bus's object proxies, which the
// next test's TearDown() frees. The dangling pointer check then fails the test
// after that, so tests crash depending on which ran before them.
//
// Unit tests shouldn't depend on the host's portal, so disable it for each
// test. Appended after the base listeners, so this nests within the per-test
// FeatureList, and tests can still nest their own ScopedFeatureList.
class DisableGlobalShortcutsPortal : public testing::EmptyTestEventListener {
 public:
  void OnTestStart(const testing::TestInfo& test_info) override {
    // The feature isn't exposed in a header, so it's disabled by name.
    scoped_feature_list_.InitFromCommandLine(
        /*enable_features=*/"", /*disable_features=*/"GlobalShortcutsPortal");
  }

  void OnTestEnd(const testing::TestInfo& test_info) override {
    scoped_feature_list_.Reset();
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};
#endif  // BUILDFLAG(IS_LINUX) && BUILDFLAG(USE_DBUS)

}  // namespace

BraveUnitTestSuite::BraveUnitTestSuite(int argc, char** argv)
    : ChromeUnitTestSuite(argc, argv) {}

void BraveUnitTestSuite::Initialize() {
#if BUILDFLAG(IS_WIN) && defined(OFFICIAL_BUILD)
  // When ChromeExtensionsBrowserClient is initialized, it needs
  install_static::InitializeProductDetailsForPrimaryModule();
#endif
  // This will also add Brave resources bundle via chromium_src override.
  ChromeUnitTestSuite::Initialize();

#if BUILDFLAG(IS_LINUX) && BUILDFLAG(USE_DBUS)
  testing::UnitTest::GetInstance()->listeners().Append(
      new DisableGlobalShortcutsPortal);
#endif
}
