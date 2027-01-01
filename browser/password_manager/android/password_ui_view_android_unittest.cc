// Copyright 2017 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/password_manager/android/password_ui_view_android.h"

#include <jni.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/types/fixed_array.h"
#include "chrome/browser/password_manager/password_manager_test_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profiles_state.h"
#include "chrome/test/base/testing_browser_process.h"
#include "chrome/test/base/testing_profile.h"
#include "chrome/test/base/testing_profile_manager.h"
#include "components/password_manager/core/browser/export/password_csv_writer.h"
#include "components/password_manager/core/browser/password_form.h"
#include "components/password_manager/core/browser/password_store/password_form_converters.h"
#include "components/password_manager/core/browser/password_store/test_password_store.h"
#include "components/password_manager/core/browser/password_string.h"
#include "components/password_manager/core/browser/ui/credential_ui_entry.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace android {

using base::android::AttachCurrentThread;
using base::android::JavaRef;
using password_manager::PasswordForm;
using password_manager::TestPasswordStore;

namespace {

// Specific deleter for PasswordUiViewAndroid, which calls
// PasswordUiViewAndroid::Destroy on the object. Use this with a
// std::unique_ptr.
struct PasswordUiViewAndroidDestroyDeleter {
  inline void operator()(void* ptr) const {
    (static_cast<PasswordUiViewAndroid*>(ptr)->Destroy(nullptr));
  }
};

}  // namespace

class PasswordUiViewAndroidTest : public ::testing::Test {
 protected:
  PasswordUiViewAndroidTest()
      : testing_profile_manager_(TestingBrowserProcess::GetGlobal()),
        env_(AttachCurrentThread()) {}

  void SetUp() override {
    ASSERT_TRUE(testing_profile_manager_.SetUp());
    testing_profile_ =
        testing_profile_manager_.CreateTestingProfile("TestProfile");
    profiles::SetLastUsedProfile(testing_profile_->GetBaseName());

    store_ = CreateAndUseTestPasswordStore(testing_profile_);
    store_->Init();
    ASSERT_TRUE(temp_dir().CreateUniqueTempDir());
  }

  void TearDown() override {
    store_->ShutdownOnUIThread();
    // The fake backend posts its deletion to the current sequence.
    FlushMainSequence();
  }

  PasswordForm AddPasswordEntry(const std::string& origin,
                                const std::string& username,
                                const std::string& password) {
    PasswordForm form;
    form.url = GURL(origin);
    form.signon_realm = origin;
    form.username_value = base::UTF8ToUTF16(username);
    form.password_value =
        password_manager::PasswordString(base::UTF8ToUTF16(password));
    base::test::TestFuture<void> added_future;
    store_->AddLogin(password_manager::FromPasswordForm(form),
                     added_future.GetCallback());
    EXPECT_TRUE(added_future.Wait());
    return form;
  }

  // Waits until every task already posted to the current sequence has run.
  void FlushMainSequence() {
    base::test::TestFuture<void> flushed;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, flushed.GetCallback());
    ASSERT_TRUE(flushed.Wait());
  }

  raw_ptr<JNIEnv> env() { return env_; }
  base::ScopedTempDir& temp_dir() { return temp_dir_; }

 protected:
  raw_ptr<TestingProfile> testing_profile_;

 private:
  content::BrowserTaskEnvironment task_environment_;
  TestingProfileManager testing_profile_manager_;
  scoped_refptr<TestPasswordStore> store_;
  raw_ptr<JNIEnv> env_;
  base::ScopedTempDir temp_dir_;
};

// Test that the asynchronous processing of password serialization controlled by
// PasswordUiViewAndroid arrives at the same result as synchronous way to
// serialize the passwords.
TEST_F(PasswordUiViewAndroidTest, GetSerializedPasswords) {
  PasswordForm form =
      AddPasswordEntry("https://example.com", "username", "password");

  // Let the PasswordCSVWriter compute the result instead of hard-coding it,
  // because this test focuses on PasswordUIView and not on detecting changes in
  // PasswordCSVWriter.
  const std::string expected_result =
      password_manager::PasswordCSVWriter::SerializePasswords(
          {password_manager::CredentialUIEntry(form)});

  std::unique_ptr<PasswordUiViewAndroid, PasswordUiViewAndroidDestroyDeleter>
      password_ui_view(new PasswordUiViewAndroid(
          env(), JavaRef<jobject>(nullptr), testing_profile_));
  // SavedPasswordsPresenter needs time to initialize and fetch passwords.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !password_ui_view->IsWaitingForPasswordStore(env()); }));

  PasswordUiViewAndroid::SerializationResult serialized_passwords;
  password_ui_view->set_export_target_for_testing(&serialized_passwords);
  password_ui_view->HandleSerializePasswords(
      env(), temp_dir().GetPath().AsUTF8Unsafe(), nullptr, nullptr);

  ASSERT_TRUE(base::test::RunUntil([&] {
    return !serialized_passwords.exported_file_path.empty() ||
           !serialized_passwords.error.empty();
  }));
  // The buffer for actual result is 1 byte longer than the expected data to be
  // able to detect when the actual data are too long.
  base::FixedArray<char> actual_result(expected_result.size() + 1);
  int number_of_bytes_read = base::ReadFile(
      base::FilePath::FromUTF8Unsafe(serialized_passwords.exported_file_path),
      actual_result.data(), expected_result.size() + 1);
  EXPECT_EQ(static_cast<int>(expected_result.size()), number_of_bytes_read);
  EXPECT_EQ(expected_result,
            std::string(actual_result.data(),
                        (number_of_bytes_read < 0) ? 0 : number_of_bytes_read));
  EXPECT_EQ(1, serialized_passwords.entries_count);
  EXPECT_FALSE(serialized_passwords.exported_file_path.empty());
  EXPECT_EQ(std::string(), serialized_passwords.error);
}

// Test that destroying the PasswordUIView when tasks are pending does not lead
// to crashes.
TEST_F(PasswordUiViewAndroidTest, GetSerializedPasswords_Cancelled) {
  AddPasswordEntry("https://example.com", "username", "password");

  std::unique_ptr<PasswordUiViewAndroid, PasswordUiViewAndroidDestroyDeleter>
      password_ui_view(new PasswordUiViewAndroid(
          env(), JavaRef<jobject>(nullptr), testing_profile_));
  // SavedPasswordsPresenter needs time to initialize and fetch passwords.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !password_ui_view->IsWaitingForPasswordStore(env()); }));

  PasswordUiViewAndroid::SerializationResult serialized_passwords;
  serialized_passwords.entries_count = 123;
  serialized_passwords.exported_file_path = "somepath";
  password_ui_view->set_export_target_for_testing(&serialized_passwords);
  password_ui_view->HandleSerializePasswords(
      env(), temp_dir().GetPath().AsUTF8Unsafe(), nullptr, nullptr);
  // Register the PasswordUIView for deletion. It should not destruct itself
  // before the background tasks are run. The results of the background tasks
  // are waited for and then thrown out, so |serialized_passwords| should not be
  // overwritten.
  password_ui_view.reset();
  // Now run the background serialization, then its reply on this sequence,
  // which performs the deletion.
  base::ThreadPoolInstance::Get()->FlushForTesting();
  FlushMainSequence();
  EXPECT_EQ(123, serialized_passwords.entries_count);
  EXPECT_EQ("somepath", serialized_passwords.exported_file_path);
  EXPECT_EQ(std::string(), serialized_passwords.error);
}

// Test that an I/O error is reported.
TEST_F(PasswordUiViewAndroidTest, GetSerializedPasswords_WriteFailed) {
  AddPasswordEntry("https://example.com", "username", "password");

  std::unique_ptr<PasswordUiViewAndroid, PasswordUiViewAndroidDestroyDeleter>
      password_ui_view(new PasswordUiViewAndroid(
          env(), JavaRef<jobject>(nullptr), testing_profile_));
  // SavedPasswordsPresenter needs time to initialize and fetch passwords.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !password_ui_view->IsWaitingForPasswordStore(env()); }));

  PasswordUiViewAndroid::SerializationResult serialized_passwords;
  password_ui_view->set_export_target_for_testing(&serialized_passwords);
  password_ui_view->HandleSerializePasswords(
      env(), "/This directory cannot be created", nullptr, nullptr);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !serialized_passwords.exported_file_path.empty() ||
           !serialized_passwords.error.empty();
  }));
  EXPECT_EQ(0, serialized_passwords.entries_count);
  EXPECT_FALSE(serialized_passwords.error.empty());
}

}  //  namespace android
