/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/tor/custom_proxy_checker.h"

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/memory/scoped_refptr.h"
#include "base/synchronization/waitable_event.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/test/browser_task_environment.h"
#include "net/base/io_buffer.h"
#include "net/base/ip_address.h"
#include "net/base/ip_endpoint.h"
#include "net/base/net_errors.h"
#include "net/base/test_completion_callback.h"
#include "net/log/net_log.h"
#include "net/log/net_log_source.h"
#include "net/socket/stream_socket.h"
#include "net/socket/tcp_server_socket.h"
#include "net/traffic_annotation/network_traffic_annotation_test_helper.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace tor {

namespace {

// The greeting CustomProxyChecker sends: SOCKS5, offering only
// username/password authentication.
constexpr std::string_view kExpectedGreeting("\x05\x01\x02", 3);

}  // namespace

// Runs a CustomProxyChecker on the IO thread against a loopback
// TCPServerSocket owned by the test, which plays the proxy.
class CustomProxyCheckerTest : public testing::Test {
 public:
  explicit CustomProxyCheckerTest(
      base::test::TaskEnvironment::TimeSource time_source =
          base::test::TaskEnvironment::TimeSource::SYSTEM_TIME)
      : task_environment_(content::BrowserTaskEnvironment::IO_MAINLOOP,
                          time_source) {}

  void SetUp() override {
    server_ = std::make_unique<net::TCPServerSocket>(net::NetLog::Get(),
                                                     net::NetLogSource());
    ASSERT_EQ(net::OK, server_->Listen(
                           net::IPEndPoint(net::IPAddress::IPv4Localhost(), 0),
                           1, std::nullopt));
    ASSERT_EQ(net::OK, server_->GetLocalAddress(&endpoint_));
  }

  void TearDown() override {
    // Destroy the checker on the IO thread before the task environment goes.
    checker_.reset();
    base::test::TestFuture<void> destroyed;
    content::GetIOThreadTaskRunner({})->PostTask(FROM_HERE,
                                                 destroyed.GetCallback());
    ASSERT_TRUE(destroyed.Wait());
  }

 protected:
  // Starts a check of the test server.
  void StartCheck(base::test::TestFuture<bool>& result) {
    checker_ =
        std::make_unique<CustomProxyChecker>(endpoint_, result.GetCallback());
  }

  void Accept() {
    net::TestCompletionCallback callback;
    ASSERT_EQ(net::OK, callback.GetResult(
                           server_->Accept(&client_, callback.callback())));
  }

  // Reads exactly `expected.size()` bytes from the checker.
  void ExpectReceived(std::string_view expected) {
    std::string received;
    while (received.size() < expected.size()) {
      auto buffer = base::MakeRefCounted<net::IOBufferWithSize>(
          expected.size() - received.size());
      net::TestCompletionCallback callback;
      const int rv = callback.GetResult(
          client_->Read(buffer.get(), buffer->size(), callback.callback()));
      ASSERT_GT(rv, 0);
      received.append(buffer->data(), static_cast<size_t>(rv));
    }
    EXPECT_EQ(expected, received);
  }

  // Reads from the checker until it closes the connection.
  void ExpectEndOfStream() {
    while (true) {
      auto buffer = base::MakeRefCounted<net::IOBufferWithSize>(16);
      net::TestCompletionCallback callback;
      const int rv = callback.GetResult(
          client_->Read(buffer.get(), buffer->size(), callback.callback()));
      ASSERT_GE(rv, 0);
      if (rv == 0) {
        return;
      }
    }
  }

  void Send(std::string_view data) {
    auto buffer = base::MakeRefCounted<net::DrainableIOBuffer>(
        base::MakeRefCounted<net::StringIOBuffer>(std::string(data)),
        data.size());
    while (buffer->BytesRemaining() > 0) {
      net::TestCompletionCallback callback;
      const int rv = callback.GetResult(
          client_->Write(buffer.get(), buffer->BytesRemaining(),
                         callback.callback(), TRAFFIC_ANNOTATION_FOR_TESTS));
      ASSERT_GT(rv, 0);
      buffer->DidConsume(rv);
    }
  }

  // Answers the checker's greeting with `reply` and returns the result.
  bool CheckWithReply(std::string_view reply) {
    base::test::TestFuture<bool> result;
    StartCheck(result);
    Accept();
    ExpectReceived(kExpectedGreeting);
    Send(reply);
    return result.Get();
  }

  content::BrowserTaskEnvironment task_environment_;
  std::unique_ptr<net::TCPServerSocket> server_;
  std::unique_ptr<net::StreamSocket> client_;
  net::IPEndPoint endpoint_;
  std::unique_ptr<CustomProxyChecker> checker_;
};

TEST_F(CustomProxyCheckerTest, AcceptsUsernamePassword) {
  EXPECT_TRUE(CheckWithReply("\x05\x02"));
}

TEST_F(CustomProxyCheckerTest, AcceptsReplySplitAcrossWrites) {
  base::test::TestFuture<bool> result;
  StartCheck(result);
  Accept();
  ExpectReceived(kExpectedGreeting);
  Send("\x05");
  Send("\x02");
  EXPECT_TRUE(result.Get());
}

TEST_F(CustomProxyCheckerTest, RejectsUnusableReplies) {
  struct {
    const char* name;
    std::string_view reply;
  } constexpr kCases[] = {
      // Tor windows always send credentials, so a proxy that picks "no
      // authentication" anyway could not serve them.
      {"NoAuthentication", std::string_view("\x05\x00", 2)},
      {"NoAcceptableMethod", "\x05\xff"},
      {"WrongVersion", "\x04\x02"},
      {"HttpServer", "HTTP/1.1 400 Bad Request\r\n\r\n"},
  };
  for (const auto& test_case : kCases) {
    SCOPED_TRACE(test_case.name);
    EXPECT_FALSE(CheckWithReply(test_case.reply));
  }
}

TEST_F(CustomProxyCheckerTest, FailsWhenConnectionClosesEarly) {
  base::test::TestFuture<bool> result;
  StartCheck(result);
  Accept();
  ExpectReceived(kExpectedGreeting);
  Send("\x05");
  client_.reset();
  EXPECT_FALSE(result.Get());
}

TEST_F(CustomProxyCheckerTest, FailsWhenNothingListens) {
  server_.reset();
  base::test::TestFuture<bool> result;
  StartCheck(result);
  EXPECT_FALSE(result.Get());
}

// The result is already posted to the caller's sequence when the checker goes
// away: the callback must not run.
TEST_F(CustomProxyCheckerTest, DestroyingCheckerDropsPostedResult) {
  // The caller's sequence. A task blocks it until the result is posted, then
  // destroys the checker, so the result is queued behind the destruction.
  const scoped_refptr<base::SequencedTaskRunner> caller =
      base::ThreadPool::CreateSequencedTaskRunner({});
  std::unique_ptr<CustomProxyChecker> checker;
  std::atomic<bool> callback_ran = false;
  base::WaitableEvent result_posted;

  base::WaitableEvent started;
  caller->PostTask(FROM_HERE, base::BindLambdaForTesting([&] {
                     checker = std::make_unique<CustomProxyChecker>(
                         endpoint_, base::BindLambdaForTesting(
                                        [&](bool) { callback_ran = true; }));
                   }));
  caller->PostTask(FROM_HERE, base::BindLambdaForTesting([&] {
                     base::ScopedAllowBaseSyncPrimitivesForTesting allow_wait;
                     started.Signal();
                     result_posted.Wait();
                     checker.reset();
                   }));
  {
    base::ScopedAllowBaseSyncPrimitivesForTesting allow_wait;
    started.Wait();
  }

  Accept();
  ExpectReceived(kExpectedGreeting);
  Send("\x05\x02");
  // The checker posts its result right after it closes its socket, and both
  // happen in one task on the IO thread, so end of stream means it's posted.
  ExpectEndOfStream();
  result_posted.Signal();

  base::test::TestFuture<void> drained;
  caller->PostTaskAndReply(FROM_HERE, base::DoNothing(), drained.GetCallback());
  ASSERT_TRUE(drained.Wait());
  EXPECT_FALSE(callback_ran);
}

// Mock time, so the check's timeout can be reached without waiting for it.
class CustomProxyCheckerTimeoutTest : public CustomProxyCheckerTest {
 public:
  CustomProxyCheckerTimeoutTest()
      : CustomProxyCheckerTest(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}
};

// The listen backlog completes the TCP connection without Accept(), so the
// checker sends its greeting and then waits for a reply that never comes.
// Nothing here spins a RunLoop, which would let mock time jump to the timeout
// on its own.
TEST_F(CustomProxyCheckerTimeoutTest, FailsWhenProxyNeverReplies) {
  base::test::TestFuture<bool> result;
  StartCheck(result);

  task_environment_.FastForwardBy(CustomProxyChecker::kTimeout -
                                  base::Milliseconds(1));
  EXPECT_FALSE(result.IsReady());

  task_environment_.FastForwardBy(base::Milliseconds(1));
  ASSERT_TRUE(result.IsReady());
  EXPECT_FALSE(result.Get());
}

}  // namespace tor
