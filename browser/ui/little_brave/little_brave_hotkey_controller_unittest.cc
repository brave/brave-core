/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/little_brave/little_brave_hotkey_controller.h"

#include <set>
#include <string>

#include "base/test/scoped_feature_list.h"
#include "brave/browser/ui/little_brave/little_brave_features.h"
#include "brave/browser/ui/little_brave/little_brave_prefs.h"
#include "build/build_config.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/accelerators/command.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/native_ui_types.h"

namespace little_brave {

namespace {

class FakeGlobalAcceleratorListener : public ui::GlobalAcceleratorListener {
 public:
  FakeGlobalAcceleratorListener() = default;
  ~FakeGlobalAcceleratorListener() override = default;

  const std::set<ui::Accelerator>& listening() const { return listening_; }

 private:
  void StartListening() override {}
  void StopListening() override {}
  bool StartListeningForAccelerator(
      const ui::Accelerator& accelerator) override {
    listening_.insert(accelerator);
    return true;
  }
  void StopListeningForAccelerator(
      const ui::Accelerator& accelerator) override {
    listening_.erase(accelerator);
  }

  std::set<ui::Accelerator> listening_;
};

// Like the XDG global shortcuts portal listener on Linux: the hotkey is
// offered through OnCommandsChanged() instead of RegisterAccelerator().
class FakeExternalAcceleratorListener : public FakeGlobalAcceleratorListener {
 public:
  bool IsRegistrationHandledExternally() const override { return true; }

  void OnCommandsChanged(
      const std::string& accelerator_group_id,
      const std::string& profile_id,
      const ui::CommandMap& commands,
      gfx::AcceleratedWidget widget,
      base::RepeatingCallback<void(const std::string&, const std::string&)>
          execute_command) override {
    accelerator_group_id_ = accelerator_group_id;
    commands_ = commands;
  }

  const std::string& accelerator_group_id() const {
    return accelerator_group_id_;
  }
  const ui::CommandMap& commands() const { return commands_; }

 private:
  std::string accelerator_group_id_;
  ui::CommandMap commands_;
};

ui::Accelerator GetDefaultHotkey() {
#if BUILDFLAG(IS_MAC)
  return ui::Accelerator(
      ui::VKEY_N, ui::EF_COMMAND_DOWN | ui::EF_ALT_DOWN | ui::EF_SHIFT_DOWN);
#else
  return ui::Accelerator(
      ui::VKEY_N, ui::EF_CONTROL_DOWN | ui::EF_ALT_DOWN | ui::EF_SHIFT_DOWN);
#endif
}

}  // namespace

class LittleBraveHotkeyControllerTest : public testing::Test {
 public:
  LittleBraveHotkeyControllerTest() {
    feature_list_.InitAndEnableFeature(features::kLittleBrave);
    prefs::RegisterLocalStatePrefs(local_state_.registry());
  }

  void TearDown() override { controller()->Shutdown(); }

  LittleBraveHotkeyController* controller() {
    return LittleBraveHotkeyController::GetInstance();
  }

 protected:
  base::test::ScopedFeatureList feature_list_;
  TestingPrefServiceSimple local_state_;
  FakeGlobalAcceleratorListener listener_;
};

TEST_F(LittleBraveHotkeyControllerTest, RegistersDefaultHotkey) {
  controller()->Init(&local_state_, &listener_);

  EXPECT_EQ(GetDefaultHotkey(), controller()->registered_hotkey());
  EXPECT_EQ(std::set<ui::Accelerator>({GetDefaultHotkey()}),
            listener_.listening());
}

TEST_F(LittleBraveHotkeyControllerTest, FollowsEnabledPref) {
  controller()->Init(&local_state_, &listener_);

  local_state_.SetBoolean(prefs::kHotkeyEnabled, false);
  EXPECT_TRUE(controller()->registered_hotkey().IsEmpty());
  EXPECT_TRUE(listener_.listening().empty());

  local_state_.SetBoolean(prefs::kHotkeyEnabled, true);
  EXPECT_EQ(GetDefaultHotkey(), controller()->registered_hotkey());
}

TEST_F(LittleBraveHotkeyControllerTest, FollowsLittleBraveEnabledPref) {
  controller()->Init(&local_state_, &listener_);

  // Turning Little Brave off in settings drops the hotkey too.
  local_state_.SetBoolean(prefs::kEnabled, false);
  EXPECT_TRUE(controller()->registered_hotkey().IsEmpty());
  EXPECT_TRUE(listener_.listening().empty());

  local_state_.SetBoolean(prefs::kEnabled, true);
  EXPECT_EQ(GetDefaultHotkey(), controller()->registered_hotkey());
}

TEST_F(LittleBraveHotkeyControllerTest, FollowsHotkeyPref) {
  controller()->Init(&local_state_, &listener_);

  local_state_.SetString(prefs::kHotkey, "Control+Alt+KeyL");
  const ui::Accelerator expected(ui::VKEY_L,
                                 ui::EF_CONTROL_DOWN | ui::EF_ALT_DOWN);
  EXPECT_EQ(expected, controller()->registered_hotkey());
  EXPECT_EQ(std::set<ui::Accelerator>({expected}), listener_.listening());
}

TEST_F(LittleBraveHotkeyControllerTest, NothingRegisteredWhenFeatureOff) {
  base::test::ScopedFeatureList disabled;
  disabled.InitAndDisableFeature(features::kLittleBrave);

  controller()->Init(&local_state_, &listener_);
  EXPECT_TRUE(controller()->registered_hotkey().IsEmpty());
  EXPECT_TRUE(listener_.listening().empty());
}

TEST_F(LittleBraveHotkeyControllerTest, OffersHotkeyToExternalListener) {
  FakeExternalAcceleratorListener external;
  controller()->Init(&local_state_, &external);

  EXPECT_TRUE(external.listening().empty());
  EXPECT_FALSE(external.accelerator_group_id().empty());
  ASSERT_EQ(1u, external.commands().size());
  const ui::Command& command = external.commands().begin()->second;
  EXPECT_TRUE(command.global());
  EXPECT_EQ(GetDefaultHotkey(), command.accelerator());

  // Disabling the hotkey withdraws it.
  local_state_.SetBoolean(prefs::kHotkeyEnabled, false);
  EXPECT_TRUE(external.commands().empty());

  local_state_.SetBoolean(prefs::kHotkeyEnabled, true);
  EXPECT_EQ(1u, external.commands().size());

  controller()->Shutdown();
  EXPECT_TRUE(external.commands().empty());
}

TEST_F(LittleBraveHotkeyControllerTest, ShutdownUnregisters) {
  controller()->Init(&local_state_, &listener_);
  controller()->Shutdown();

  EXPECT_TRUE(controller()->registered_hotkey().IsEmpty());
  EXPECT_TRUE(listener_.listening().empty());
}

}  // namespace little_brave
