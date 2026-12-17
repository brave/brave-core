// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ios/web/webui/mojo_facade.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/check_op.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/test/ios/wait_util.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "ios/web/public/test/fakes/fake_web_frame.h"
#include "ios/web/public/test/fakes/fake_web_frames_manager.h"
#include "ios/web/public/test/fakes/fake_web_state.h"
#include "ios/web/public/test/web_test.h"
#include "ios/web/test/mojo_test.test-mojom.h"
#include "ios/web/test/test_url_constants.h"
#include "testing/gtest_mac.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_util.h"

using base::test::ios::kWaitForJSCompletionTimeout;
using base::test::ios::WaitUntilConditionOrTimeout;

namespace web {

namespace {

constexpr char16_t kExpectedWatchCallbackWithReadScript[] =
    u"Mojo.internal.fetchNextMessageFromNative(pipeId, readResult); "
    u"Mojo.internal.watchCallbacksHolder.callCallback(callbackId, result);";

class FakeWebStateWithInterfaceBinder : public FakeWebState {
 public:
  // Stands in for a revoked main-frame Mojo capability.
  void set_has_interface_binder(bool has_interface_binder) {
    has_interface_binder_ = has_interface_binder;
  }

  InterfaceBinder* GetInterfaceBinderForMainFrame() override {
    return has_interface_binder_ ? &interface_binder_ : nullptr;
  }

 private:
  bool has_interface_binder_ = true;
  InterfaceBinder interface_binder_{this};
};

// A trusted WebUI URL on `host`, standing in for a chrome:// WebUI.
// `FakeWebClient` registers `kTestWebUIScheme` and chrome-untrusted:// as
// standard schemes, which MojoFacade needs for a non-opaque origin.
GURL TrustedWebUIURL(std::string_view host) {
  return GURL(std::string(kTestWebUIScheme) + "://" + std::string(host) + "/");
}

// Host of the fixture's main frame.
constexpr char kMainHost[] = "test-main";
// The poll loop's own JavaScript. Every facade re-arms on its frame, and a
// retry can land at any point, so it is noise for tests that care about what
// MojoFacade delivers to a frame.
constexpr char16_t kPollScript[] =
    u"return await Mojo.internal.fetchNextMessageFromJS();";
// Origin of the fixture's child frame, standing in for AI Chat's
// chrome-untrusted:// conversation-entries iframe.
constexpr char kChildOriginSpec[] = "chrome-untrusted://test-child";

}  // namespace

// Frame type enum for parameterized tests.
enum class FrameType { kMainFrame, kChildFrame };

// A test fixture for MojoFacade's per-host behaviour. Copies the helper
// methods from //ios/web/webui/mojo_facade_unittest.mm, adding a child frame
// alongside the main one and a facade bound to that frame's origin, mirroring
// the second WebUIIOS Brave creates for a chrome-untrusted:// frame.
class MojoFacadeTest : public WebTest {
 protected:
  MojoFacadeTest() {
    auto web_frames_manager = std::make_unique<web::FakeWebFramesManager>();
    frames_manager_ = web_frames_manager.get();
    web_state_.SetWebFramesManager(std::move(web_frames_manager));
    const GURL main_url = TrustedWebUIURL(kMainHost);
    facade_ = std::make_unique<MojoFacade>(&web_state_,
                                           url::Origin::Create(main_url));

    // Each facade serves the frame of its own origin.
    auto main_frame = FakeWebFrame::CreateMainWebFrame(main_url);
    auto child_frame =
        FakeWebFrame::CreateChildWebFrame(GURL(kChildOriginSpec));

    main_frame_ = main_frame.get();
    child_frame_ = child_frame.get();
    frames_manager_->AddWebFrame(std::move(main_frame));
    frames_manager_->AddWebFrame(std::move(child_frame));

    child_facade_ = std::make_unique<MojoFacade>(
        &web_state_, url::Origin::Create(GURL(kChildOriginSpec)));

    main_frame_->ClearJavaScriptCallHistory();
    child_frame_->ClearJavaScriptCallHistory();
  }

  FakeWebFrame* main_frame() { return main_frame_; }
  FakeWebFrame* child_frame() { return child_frame_; }
  // The facade serving the main frame, which also owns the sub-frame facades.
  MojoFacade* facade() { return facade_.get(); }
  MojoFacade* child_facade() { return child_facade_.get(); }
  FakeWebStateWithInterfaceBinder& web_state() { return web_state_; }
  FakeWebFramesManager* frames_manager() { return frames_manager_; }

  MojoFacade* FacadeForType(FrameType frame_type) {
    return frame_type == FrameType::kMainFrame ? facade() : child_facade();
  }

  FakeWebFrame* FrameForType(FrameType frame_type) {
    return frame_type == FrameType::kMainFrame ? main_frame() : child_frame();
  }

  base::Value HandleMessage(MojoFacade* facade,
                            const base::DictValue& message) {
    base::test::TestFuture<int, base::Value> future;
    facade->HandleMojoMessage(0, &message, future.GetCallback());
    return std::get<1>(future.Take());
  }

  // Creates a message pipe as `facade`'s frame would, with `handle0_id` and
  // `handle1_id` standing in for the ids that frame's own
  // Mojo.nextAvailableHandleId counter hands out.
  void CreateMessagePipeWithIds(MojoFacade* facade,
                                int handle0_id,
                                int handle1_id,
                                uint32_t* handle0,
                                uint32_t* handle1) {
    base::DictValue create;
    create.Set("name", "Mojo.createMessagePipe");
    base::DictValue args;
    args.Set("handle0Id", handle0_id);
    args.Set("handle1Id", handle1_id);
    create.Set("args", std::move(args));
    base::Value response = HandleMessage(facade, create);

    ASSERT_TRUE(response.is_dict());
    const base::DictValue& response_dict = response.GetDict();
    ASSERT_EQ(static_cast<int>(MOJO_RESULT_OK),
              response_dict.FindInt("result"));
    std::optional<int> returned_handle0 = response_dict.FindInt("handle0");
    std::optional<int> returned_handle1 = response_dict.FindInt("handle1");
    ASSERT_TRUE(returned_handle0.has_value());
    ASSERT_TRUE(returned_handle1.has_value());
    *handle0 = static_cast<uint32_t>(*returned_handle0);
    *handle1 = static_cast<uint32_t>(*returned_handle1);
  }

  void CreateMessagePipe(MojoFacade* facade,
                         uint32_t* handle0,
                         uint32_t* handle1) {
    int handle0_id = next_handle_id_++;
    int handle1_id = next_handle_id_++;
    CreateMessagePipeWithIds(facade, handle0_id, handle1_id, handle0, handle1);
  }

  void CloseHandle(MojoFacade* facade, uint32_t handle) {
    base::DictValue close;
    close.Set("name", "MojoHandle.close");
    base::DictValue args;
    args.Set("handle", static_cast<int>(handle));
    close.Set("args", std::move(args));
    EXPECT_TRUE(HandleMessage(facade, close).is_none());
  }

  int WatchHandle(MojoFacade* facade, uint32_t handle, int callback_id) {
    base::DictValue watch;
    watch.Set("name", "MojoHandle.watch");
    base::DictValue args;
    args.Set("handle", static_cast<int>(handle));
    args.Set("signals", static_cast<int>(MOJO_HANDLE_SIGNAL_READABLE));
    args.Set("callbackId", callback_id);
    watch.Set("args", std::move(args));
    base::Value result = HandleMessage(facade, watch);
    EXPECT_TRUE(result.is_int());
    return result.is_int() ? result.GetInt() : 0;
  }

  void CancelWatch(MojoFacade* facade, int watch_id) {
    base::DictValue cancel_watch;
    cancel_watch.Set("name", "MojoWatcher.cancel");
    base::DictValue args;
    args.Set("watchId", watch_id);
    cancel_watch.Set("args", std::move(args));
    EXPECT_TRUE(HandleMessage(facade, cancel_watch).is_none());
  }

  void WriteMessage(MojoFacade* facade,
                    uint32_t handle,
                    std::string_view buffer) {
    base::DictValue write;
    write.Set("name", "MojoHandle.writeMessage");
    base::DictValue args;
    args.Set("handle", static_cast<int>(handle));
    args.Set("handles", base::ListValue());
    args.Set("buffer", buffer);
    write.Set("args", std::move(args));
    base::Value result = HandleMessage(facade, write);
    ASSERT_TRUE(result.is_int());
    EXPECT_EQ(static_cast<int>(MOJO_RESULT_OK), result.GetInt());
  }

  struct JavaScriptCall {
    std::u16string script;
    base::DictValue parameters;
  };

  // Last JavaScript call on `frame` that isn't the poll loop re-arming. The
  // facade runs all of its scripts through `ExecuteAsyncJavaScript()`, so each
  // call has its entry in the parameters history.
  std::optional<JavaScriptCall> LastDeliveredJavaScriptCall(
      FakeWebFrame* frame) {
    const std::vector<std::u16string>& history =
        frame->GetJavaScriptCallHistory();
    const std::vector<base::DictValue>& params_history =
        frame->GetAsyncJavaScriptParametersHistory();
    CHECK_EQ(history.size(), params_history.size());
    for (size_t i = history.size(); i > 0; --i) {
      if (history[i - 1] != kPollScript) {
        return JavaScriptCall{history[i - 1], params_history[i - 1].Clone()};
      }
    }
    return std::nullopt;
  }

  JavaScriptCall WaitForLastJavaScriptCallOnFrame(FakeWebFrame* frame) {
    EXPECT_TRUE(WaitUntilConditionOrTimeout(
        kWaitForJSCompletionTimeout, /*run_message_loop=*/true, ^bool {
          return LastDeliveredJavaScriptCall(frame).has_value();
        }));

    std::optional<JavaScriptCall> last_js_call =
        LastDeliveredJavaScriptCall(frame);
    frame->ClearJavaScriptCallHistory();
    return last_js_call ? std::move(*last_js_call) : JavaScriptCall();
  }

  // `buffer` holds the bytes the watched pipe is expected to yield, defaulting
  // to "ABCD".
  void ExpectWatchCallback(const JavaScriptCall& call,
                           uint32_t handle,
                           int callback_id,
                           std::vector<int> buffer = {65, 66, 67, 68}) {
    EXPECT_EQ(kExpectedWatchCallbackWithReadScript, call.script);
    EXPECT_EQ(static_cast<int>(handle), call.parameters.FindInt("pipeId"));
    EXPECT_EQ(callback_id, call.parameters.FindInt("callbackId"));
    EXPECT_EQ(static_cast<int>(MOJO_RESULT_OK),
              call.parameters.FindInt("result"));
    const base::DictValue* read_result = call.parameters.FindDict("readResult");
    ASSERT_NE(nullptr, read_result);
    EXPECT_EQ(static_cast<int>(MOJO_RESULT_OK), read_result->FindInt("result"));
    const base::ListValue* handles = read_result->FindList("handles");
    ASSERT_NE(nullptr, handles);
    EXPECT_TRUE(handles->empty());
    const base::ListValue* read_buffer = read_result->FindList("buffer");
    ASSERT_NE(nullptr, read_buffer);
    base::ListValue expected_buffer;
    for (int byte : buffer) {
      expected_buffer.Append(byte);
    }
    EXPECT_EQ(expected_buffer, *read_buffer);
  }

 private:
  url::ScopedSchemeRegistryForTests scoped_scheme_registry_;
  int next_handle_id_ = 1;
  FakeWebStateWithInterfaceBinder web_state_;
  raw_ptr<web::FakeWebFramesManager> frames_manager_;
  raw_ptr<FakeWebFrame> main_frame_;
  raw_ptr<FakeWebFrame> child_frame_;
  std::unique_ptr<MojoFacade> facade_;
  std::unique_ptr<MojoFacade> child_facade_;
};

// Parameterized test fixture for frame-specific tests. Logic is copied from
// //ios/web/webui/mojo_facade_unittest.mm, run against both the main and
// child frames to verify each facade drives the frame it serves rather than
// always the main frame.
class MojoFacadeWatchFramesTest
    : public MojoFacadeTest,
      public ::testing::WithParamInterface<FrameType> {};

TEST_P(MojoFacadeWatchFramesTest, Watch) {
  MojoFacade* facade = FacadeForType(GetParam());
  FakeWebFrame* test_frame = FrameForType(GetParam());

  uint32_t handle0, handle1;
  CreateMessagePipe(facade, &handle0, &handle1);

  const int kCallbackId = 99;
  WatchHandle(facade, handle0, kCallbackId);

  WriteMessage(facade, handle1, "QUJDRA==");  // "ABCD" in base-64

  ExpectWatchCallback(WaitForLastJavaScriptCallOnFrame(test_frame), handle0,
                      kCallbackId);

  CloseHandle(facade, handle0);
  CloseHandle(facade, handle1);
}

TEST_P(MojoFacadeWatchFramesTest, WatcherRearming) {
  MojoFacade* facade = FacadeForType(GetParam());
  FakeWebFrame* test_frame = FrameForType(GetParam());

  uint32_t handle0, handle1;
  CreateMessagePipe(facade, &handle0, &handle1);

  const int kCallbackId = 99;
  WatchHandle(facade, handle0, kCallbackId);

  WriteMessage(facade, handle1, "QUJDRA==");  // "ABCD" in base-64

  ExpectWatchCallback(WaitForLastJavaScriptCallOnFrame(test_frame), handle0,
                      kCallbackId);

  WriteMessage(facade, handle1, "QUJDRA==");  // "ABCD" in base-64

  // Check the watcher was rearmed and still targets the same frame.
  ExpectWatchCallback(WaitForLastJavaScriptCallOnFrame(test_frame), handle0,
                      kCallbackId);

  CloseHandle(facade, handle0);
  CloseHandle(facade, handle1);
}

TEST_P(MojoFacadeWatchFramesTest, CancelWatch) {
  MojoFacade* facade = FacadeForType(GetParam());
  FakeWebFrame* test_frame = FrameForType(GetParam());

  uint32_t handle0, handle1;
  CreateMessagePipe(facade, &handle0, &handle1);

  const int kCallbackId1 = 99;
  const int kCallbackId2 = 101;
  WatchHandle(facade, handle0, kCallbackId1);
  const int watch_id2 = WatchHandle(facade, handle0, kCallbackId2);

  WriteMessage(facade, handle1, "QUJDRA==");  // "ABCD" in base-64

  // Callback 1 also fires, but only the last call is kept; callback 2 finds
  // the message already read.
  JavaScriptCall call2 = WaitForLastJavaScriptCallOnFrame(test_frame);
  EXPECT_EQ(kExpectedWatchCallbackWithReadScript, call2.script);
  EXPECT_EQ(static_cast<int>(handle0), call2.parameters.FindInt("pipeId"));
  EXPECT_EQ(kCallbackId2, call2.parameters.FindInt("callbackId"));
  EXPECT_EQ(static_cast<int>(MOJO_RESULT_OK),
            call2.parameters.FindInt("result"));
  const base::DictValue* read_result2 = call2.parameters.FindDict("readResult");
  ASSERT_NE(nullptr, read_result2);
  EXPECT_EQ(static_cast<int>(MOJO_RESULT_SHOULD_WAIT),
            read_result2->FindInt("result"));

  CancelWatch(facade, watch_id2);
  WriteMessage(facade, handle1, "QUJDRA==");  // "ABCD" in base-64

  // Only the first watcher should be notified now.
  ExpectWatchCallback(WaitForLastJavaScriptCallOnFrame(test_frame), handle0,
                      kCallbackId1);

  CloseHandle(facade, handle0);
  CloseHandle(facade, handle1);
}

INSTANTIATE_TEST_SUITE_P(FrameTypes,
                         MojoFacadeWatchFramesTest,
                         ::testing::Values(FrameType::kMainFrame,
                                           FrameType::kChildFrame));

// Tests that consuming a handle in one frame leaves the identically numbered
// handle of another frame alone. Every frame runs its own copy of
// ui/webui/resources/js/ios/mojo_api.js, whose Mojo.nextAvailableHandleId
// counter restarts at 1 per JS context, so AI Chat's WebUI page and the
// chrome-untrusted:// conversation iframe it embeds routinely mint the same
// ids. Sharing one pipe table across frames, the close below erased the
// entry the main frame was still using, so the write that follows failed
// with MOJO_RESULT_INVALID_ARGUMENT.
TEST_F(MojoFacadeTest, HandleIdsAreIndependentPerFrame) {
  uint32_t main_handle0, main_handle1;
  CreateMessagePipeWithIds(facade(), 1, 2, &main_handle0, &main_handle1);

  uint32_t child_handle0, child_handle1;
  CreateMessagePipeWithIds(child_facade(), 1, 2, &child_handle0,
                           &child_handle1);

  // Both frames handed out the very same ids.
  ASSERT_EQ(main_handle0, child_handle0);
  ASSERT_EQ(main_handle1, child_handle1);

  CloseHandle(child_facade(), child_handle0);
  CloseHandle(child_facade(), child_handle1);

  // The main frame's pipe must still be intact and writable.
  WriteMessage(facade(), main_handle0, "QUJDRA==");  // "ABCD" in base-64

  CloseHandle(facade(), main_handle0);
  CloseHandle(facade(), main_handle1);
}

// Tests that a watch notification reads from the pipe of the frame that
// created the watch, rather than whichever frame last claimed that handle id.
TEST_F(MojoFacadeTest, WatchReadsTheOwningFramesPipe) {
  uint32_t main_handle0, main_handle1;
  CreateMessagePipeWithIds(facade(), 1, 2, &main_handle0, &main_handle1);

  uint32_t child_handle0, child_handle1;
  CreateMessagePipeWithIds(child_facade(), 1, 2, &child_handle0,
                           &child_handle1);

  const int kMainCallbackId = 99;
  const int kChildCallbackId = 101;
  WatchHandle(facade(), main_handle0, kMainCallbackId);
  WatchHandle(child_facade(), child_handle0, kChildCallbackId);

  // Give each frame's pipe a payload of its own.
  WriteMessage(facade(), main_handle1, "QUJDRA==");         // "ABCD"
  WriteMessage(child_facade(), child_handle1, "RUZHSA==");  // "EFGH"

  ExpectWatchCallback(WaitForLastJavaScriptCallOnFrame(main_frame()),
                      main_handle0, kMainCallbackId, {65, 66, 67, 68});
  ExpectWatchCallback(WaitForLastJavaScriptCallOnFrame(child_frame()),
                      child_handle0, kChildCallbackId, {69, 70, 71, 72});

  CloseHandle(facade(), main_handle0);
  CloseHandle(facade(), main_handle1);
  CloseHandle(child_facade(), child_handle0);
  CloseHandle(child_facade(), child_handle1);
}

// Tests that a sub-frame's watch doesn't outlive the frame that created it,
// as would happen if e.g. AI Chat's untrusted conversation-entries iframe is
// torn down while a watch is still pending.
TEST_F(MojoFacadeTest, WatchIsErasedWhenOwningFrameDisappears) {
  const std::string frame_id = child_frame()->GetFrameId();

  uint32_t handle0, handle1;
  CreateMessagePipe(child_facade(), &handle0, &handle1);

  const int kCallbackId = 99;
  WatchHandle(child_facade(), handle0, kCallbackId);

  // Signal the pipe so the watcher posts its notification, but don't let the
  // run loop deliver it yet.
  WriteMessage(child_facade(), handle1, "QUJDRA==");  // "ABCD" in base-64

  // `child_frame()` is dangling after this call.
  frames_manager()->RemoveWebFrame(frame_id);

  // The pending notification must be dropped along with the frame, rather
  // than landing on the main frame. A short wait is enough: the watcher had
  // already posted before the frame went away, so a notification that was
  // going to arrive would do so within a few run loop turns.
  EXPECT_FALSE(WaitUntilConditionOrTimeout(
      base::Milliseconds(500), /*run_message_loop=*/true, ^bool {
        return LastDeliveredJavaScriptCall(main_frame()).has_value();
      }));
}

// Tests that each facade serves the frame of its own origin, rather than both
// polling the main frame and splitting its message stream.
TEST_F(MojoFacadeTest, EachFacadeServesItsOwnHostsFrame) {
  uint32_t main_handle0, main_handle1;
  CreateMessagePipeWithIds(facade(), 1, 2, &main_handle0, &main_handle1);

  const int kMainCallbackId = 99;
  const int kChildCallbackId = 101;
  WatchHandle(facade(), main_handle0, kMainCallbackId);

  uint32_t child_handle0, child_handle1;
  CreateMessagePipeWithIds(child_facade(), 1, 2, &child_handle0,
                           &child_handle1);
  WatchHandle(child_facade(), child_handle0, kChildCallbackId);

  // Each frame's JS counter starts at 1, so both facades hand out the same
  // ids. They must stay in separate tables.
  ASSERT_EQ(main_handle0, child_handle0);

  WriteMessage(facade(), main_handle1, "QUJDRA==");         // "ABCD"
  WriteMessage(child_facade(), child_handle1, "RUZHSA==");  // "EFGH"

  // Each notification is delivered to the frame whose facade owns the pipe.
  ExpectWatchCallback(WaitForLastJavaScriptCallOnFrame(main_frame()),
                      main_handle0, kMainCallbackId, {65, 66, 67, 68});
  ExpectWatchCallback(WaitForLastJavaScriptCallOnFrame(child_frame()),
                      child_handle0, kChildCallbackId, {69, 70, 71, 72});

  CloseHandle(facade(), main_handle0);
  CloseHandle(facade(), main_handle1);
  CloseHandle(child_facade(), child_handle0);
  CloseHandle(child_facade(), child_handle1);
}

// Tests the chrome-untrusted:// per-origin interface allowlist gate on
// Mojo.bindInterface (InterfaceBinder::IsAllowedForOrigin, see
// brave/chromium_src/ios/web/public/web_state.h).
class MojoFacadeBindInterfaceOriginTest : public MojoFacadeTest {
 protected:
  // Adds a frame with the given origin and returns a facade bound to it, as
  // the WebUIIOS created for that origin would own.
  MojoFacade* AddFrameWithOrigin(const GURL& origin) {
    auto frame = FakeWebFrame::Create("originTestFrameId",
                                      /*is_main_frame=*/false, origin);
    frames_manager()->AddWebFrame(std::move(frame));
    origin_facade_ =
        std::make_unique<MojoFacade>(&web_state(), url::Origin::Create(origin));
    return origin_facade_.get();
  }

  // Attempts Mojo.bindInterface for `interface_name` from `facade`'s frame,
  // and reports whether the interface's registered callback actually ran.
  bool TryBindInterface(MojoFacade* facade, const std::string& interface_name) {
    uint32_t handle0, handle1;
    CreateMessagePipe(facade, &handle0, &handle1);

    base::DictValue connect;
    connect.Set("name", "Mojo.bindInterface");
    base::DictValue args;
    args.Set("interfaceName", interface_name);
    args.Set("requestHandle", static_cast<int>(handle0));
    connect.Set("args", std::move(args));

    HandleMessage(facade, connect);
    CloseHandle(facade, handle1);
    return interface_bound_;
  }

  void RegisterUntrustedInterface(const GURL& origin) {
    web_state()
        .GetInterfaceBinderForMainFrame()
        ->AddUntrustedInterface<web::mojom::TestUIHandlerMojo>(
            origin,
            base::BindRepeating(
                [](bool* bound_flag,
                   mojo::PendingReceiver<web::mojom::TestUIHandlerMojo>) {
                  *bound_flag = true;
                },
                &interface_bound_));
  }

  // Registers the interface via the ordinary (non-origin-scoped) path,
  // which isn't subject to the chrome-untrusted:// allowlist at all.
  void RegisterTrustedInterface() {
    web_state().GetInterfaceBinderForMainFrame()->AddInterface(
        web::mojom::TestUIHandlerMojo::Name_,
        base::BindRepeating(
            [](bool* bound_flag, mojo::GenericPendingReceiver*) {
              *bound_flag = true;
            },
            &interface_bound_));
  }

  std::unique_ptr<MojoFacade> origin_facade_;
  bool interface_bound_ = false;
};

TEST_F(MojoFacadeBindInterfaceOriginTest, AllowedForRegisteredOrigin) {
  const GURL kAllowedOrigin("chrome-untrusted://allowed-host");
  RegisterUntrustedInterface(kAllowedOrigin);
  MojoFacade* facade = AddFrameWithOrigin(kAllowedOrigin);
  ASSERT_NE(nullptr, facade);

  EXPECT_TRUE(TryBindInterface(facade, web::mojom::TestUIHandlerMojo::Name_));
}

TEST_F(MojoFacadeBindInterfaceOriginTest, BlockedForUnregisteredOrigin) {
  const GURL kAllowedOrigin("chrome-untrusted://allowed-host");
  RegisterUntrustedInterface(kAllowedOrigin);
  MojoFacade* facade =
      AddFrameWithOrigin(GURL("chrome-untrusted://blocked-host"));
  ASSERT_NE(nullptr, facade);

  EXPECT_FALSE(TryBindInterface(facade, web::mojom::TestUIHandlerMojo::Name_));
}

TEST_F(MojoFacadeBindInterfaceOriginTest, NotGatedForTrustedOrigin) {
  // Ordinary (non-origin-scoped) interfaces aren't subject to the
  // chrome-untrusted:// allowlist; binding from a trusted WebUI frame should
  // go through even without any AddUntrustedInterface registration.
  RegisterTrustedInterface();
  MojoFacade* facade = AddFrameWithOrigin(TrustedWebUIURL("test-host"));
  ASSERT_NE(nullptr, facade);

  EXPECT_TRUE(TryBindInterface(facade, web::mojom::TestUIHandlerMojo::Name_));
}

TEST_F(MojoFacadeBindInterfaceOriginTest, BlockedWithoutInterfaceBinder) {
  // The allowlist lives on the binder, which is null once the main-frame Mojo
  // capability is revoked: binding from an untrusted frame must fail rather
  // than dereference it.
  const GURL kAllowedOrigin("chrome-untrusted://allowed-host");
  RegisterUntrustedInterface(kAllowedOrigin);
  MojoFacade* facade = AddFrameWithOrigin(kAllowedOrigin);
  ASSERT_NE(nullptr, facade);

  web_state().set_has_interface_binder(false);

  EXPECT_FALSE(TryBindInterface(facade, web::mojom::TestUIHandlerMojo::Name_));
}

}  // namespace web
