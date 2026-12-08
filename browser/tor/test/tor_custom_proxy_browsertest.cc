/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "base/containers/unique_ptr_adapters.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/threading/sequence_bound.h"
#include "base/time/time.h"
#include "brave/components/tor/tor_launcher_factory.h"
#include "brave/components/tor/tor_launcher_observer.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/test/browser_test.h"
#include "net/base/io_buffer.h"
#include "net/base/ip_address.h"
#include "net/base/ip_endpoint.h"
#include "net/base/net_errors.h"
#include "net/log/net_log.h"
#include "net/log/net_log_source.h"
#include "net/socket/stream_socket.h"
#include "net/socket/tcp_server_socket.h"
#include "net/traffic_annotation/network_traffic_annotation_test_helper.h"

namespace {

// A SOCKS5 proxy (RFC 1928) that answers the method negotiation and nothing
// more. Lives on the IO thread; own it with base::SequenceBound.
class FakeSocks5Proxy {
 public:
  explicit FakeSocks5Proxy(base::RepeatingClosure on_greeting)
      : on_greeting_(std::move(on_greeting)) {
    DETACH_FROM_SEQUENCE(sequence_checker_);
  }

  // Makes every later greeting fail with "no acceptable methods".
  void RefuseGreetings() {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    refuse_greetings_ = true;
  }

  // Runs `closure` once, on the next greeting, just before the reply is
  // written.
  void RunBeforeNextGreetingReply(base::OnceClosure closure) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    before_greeting_reply_ = std::move(closure);
  }
  FakeSocks5Proxy(const FakeSocks5Proxy&) = delete;
  FakeSocks5Proxy& operator=(const FakeSocks5Proxy&) = delete;
  ~FakeSocks5Proxy() { DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_); }

  // Returns the address it listens on, or nullopt if it can't listen.
  std::optional<net::IPEndPoint> Start() {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    server_ = std::make_unique<net::TCPServerSocket>(net::NetLog::Get(),
                                                     net::NetLogSource());
    net::IPEndPoint endpoint;
    if (server_->Listen(net::IPEndPoint(net::IPAddress::IPv4Localhost(), 0),
                        /*backlog=*/8, std::nullopt) != net::OK ||
        server_->GetLocalAddress(&endpoint) != net::OK) {
      return std::nullopt;
    }
    Accept();
    return endpoint;
  }

 private:
  // One client connection, driven by the bytes it sends.
  class Connection {
   public:
    Connection(FakeSocks5Proxy* proxy,
               std::unique_ptr<net::StreamSocket> socket)
        : socket_(std::move(socket)), proxy_(proxy) {}

    void Start() { Read(); }

   private:
    void Read() {
      read_buffer_ = base::MakeRefCounted<net::IOBufferWithSize>(512);
      const int rv = socket_->Read(
          read_buffer_.get(), read_buffer_->size(),
          base::BindOnce(&Connection::OnRead, weak_ptr_factory_.GetWeakPtr()));
      if (rv != net::ERR_IO_PENDING) {
        OnRead(rv);
      }
    }

    void OnRead(int rv) {
      if (rv <= 0) {
        proxy_->Close(this);
        return;
      }
      received_.append(read_buffer_->data(), static_cast<size_t>(rv));
      Parse();
    }

    // Replies to the greeting once it is complete, then reads until the
    // client closes the connection.
    void Parse() {
      if (greeted_ || received_.size() < 2 ||
          received_.size() < 2u + static_cast<uint8_t>(received_[1])) {
        return Read();
      }
      const std::string methods =
          received_.substr(2, static_cast<uint8_t>(received_[1]));
      received_.clear();
      greeted_ = true;
      proxy_->on_greeting_.Run();
      if (proxy_->before_greeting_reply_) {
        std::move(proxy_->before_greeting_reply_).Run();
      }
      if (proxy_->refuse_greetings_) {
        Write(std::string({'\x05', '\xff'}));
      } else {
        Write(
            std::string({'\x05', methods.contains('\x02') ? '\x02' : '\x00'}));
      }
      Read();
    }

    // Replies are a few bytes, which a fresh socket takes whole. A short
    // write isn't handled: the client would wait for the rest until the test
    // times out.
    void Write(std::string data) {
      auto buffer = base::MakeRefCounted<net::StringIOBuffer>(std::move(data));
      std::ignore =
          socket_->Write(buffer.get(), buffer->size(), base::DoNothing(),
                         TRAFFIC_ANNOTATION_FOR_TESTS);
    }

    std::unique_ptr<net::StreamSocket> socket_;
    scoped_refptr<net::IOBufferWithSize> read_buffer_;
    std::string received_;
    bool greeted_ = false;
    raw_ptr<FakeSocks5Proxy> proxy_;
    base::WeakPtrFactory<Connection> weak_ptr_factory_{this};
  };

  void Accept() {
    const int rv = server_->Accept(
        &accepted_socket_,
        base::BindOnce(&FakeSocks5Proxy::OnAccepted, base::Unretained(this)));
    if (rv != net::ERR_IO_PENDING) {
      OnAccepted(rv);
    }
  }

  void OnAccepted(int rv) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    if (rv == net::OK) {
      auto connection =
          std::make_unique<Connection>(this, std::move(accepted_socket_));
      Connection* raw_connection = connection.get();
      connections_.push_back(std::move(connection));
      raw_connection->Start();
    }
    Accept();
  }

  void Close(Connection* connection) {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    std::erase_if(connections_, base::MatchesUniquePtr(connection));
  }

  base::RepeatingClosure on_greeting_;
  bool refuse_greetings_ = false;
  base::OnceClosure before_greeting_reply_;
  std::unique_ptr<net::TCPServerSocket> server_;
  std::unique_ptr<net::StreamSocket> accepted_socket_;
  std::vector<std::unique_ptr<Connection>> connections_;
  SEQUENCE_CHECKER(sequence_checker_);
};

class CircuitObserver : public TorLauncherObserver {
 public:
  CircuitObserver() { TorLauncherFactory::GetInstance()->AddObserver(this); }
  ~CircuitObserver() override {
    TorLauncherFactory::GetInstance()->RemoveObserver(this);
  }

  base::test::TestFuture<bool>& circuit_established() {
    return circuit_established_;
  }

  int circuit_established_count() const { return circuit_established_count_; }

 private:
  // TorLauncherObserver:
  void OnTorCircuitEstablished(bool result) override {
    ++circuit_established_count_;
    circuit_established_.SetValue(result);
  }

  base::test::TestFuture<bool> circuit_established_;
  int circuit_established_count_ = 0;
};

}  // namespace

class TorCustomProxyBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    proxy_.emplace(
        content::GetIOThreadTaskRunner({}),
        base::BindPostTask(
            base::SequencedTaskRunner::GetCurrentDefault(),
            base::BindRepeating(&TorCustomProxyBrowserTest::OnGreeting,
                                base::Unretained(this))));
    base::test::TestFuture<std::optional<net::IPEndPoint>> endpoint;
    proxy_.AsyncCall(&FakeSocks5Proxy::Start).Then(endpoint.GetCallback());
    ASSERT_TRUE(endpoint.Get());
    proxy_endpoint_ = *endpoint.Get();
  }

  void TearDownOnMainThread() override {
    TorLauncherFactory::GetInstance()->KillTorProcess();
    TorLauncherFactory::SetCustomProxyRetryDelayForTesting(std::nullopt);
    proxy_.Reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

  void OnGreeting() { ++greeting_count_; }

  void ConnectToFakeProxy() {
    TorLauncherFactory::GetInstance()->ConnectCustomProxy(proxy_endpoint_);
  }

  base::SequenceBound<FakeSocks5Proxy> proxy_;
  net::IPEndPoint proxy_endpoint_;
  int greeting_count_ = 0;
};

IN_PROC_BROWSER_TEST_F(TorCustomProxyBrowserTest, CustomProxyIsConnected) {
  CircuitObserver observer;
  ConnectToFakeProxy();
  EXPECT_TRUE(observer.circuit_established().Get());

  auto* launcher = TorLauncherFactory::GetInstance();
  EXPECT_TRUE(launcher->IsTorConnected());
  EXPECT_EQ("socks5://" + proxy_endpoint_.ToString(),
            launcher->GetTorProxyURI());
  // The bundled Tor is never started.
  EXPECT_LT(launcher->GetTorPid(), 0);

  launcher->KillTorProcess();
  EXPECT_FALSE(launcher->IsTorConnected());
  EXPECT_TRUE(launcher->GetTorProxyURI().empty());
}

// Each new Tor profile connects to the same proxy; Tor windows already open
// must stay connected.
IN_PROC_BROWSER_TEST_F(TorCustomProxyBrowserTest,
                       ConnectingToSameProxyKeepsConnection) {
  CircuitObserver observer;
  ConnectToFakeProxy();
  ASSERT_TRUE(observer.circuit_established().Get());

  ConnectToFakeProxy();
  EXPECT_TRUE(TorLauncherFactory::GetInstance()->IsTorConnected());
  EXPECT_EQ(1, observer.circuit_established_count());
  EXPECT_EQ(1, greeting_count_);
}

IN_PROC_BROWSER_TEST_F(TorCustomProxyBrowserTest,
                       UnreachableCustomProxyIsNotConnected) {
  proxy_.Reset();

  CircuitObserver observer;
  ConnectToFakeProxy();
  EXPECT_FALSE(observer.circuit_established().Get());

  auto* launcher = TorLauncherFactory::GetInstance();
  EXPECT_FALSE(launcher->IsTorConnected());
  EXPECT_TRUE(launcher->GetTorProxyURI().empty());
  EXPECT_LT(launcher->GetTorPid(), 0);
}

IN_PROC_BROWSER_TEST_F(TorCustomProxyBrowserTest,
                       FailingCustomProxyIsReportedOnce) {
  TorLauncherFactory::SetCustomProxyRetryDelayForTesting(
      base::Milliseconds(10));
  base::test::TestFuture<void> refusing;
  proxy_.AsyncCall(&FakeSocks5Proxy::RefuseGreetings)
      .Then(refusing.GetCallback());
  ASSERT_TRUE(refusing.Wait());

  CircuitObserver observer;
  ConnectToFakeProxy();
  EXPECT_FALSE(observer.circuit_established().Take());

  // A check starts only after the previous one failed and was handled, so a
  // third greeting means the first two failures reached observers.
  ASSERT_TRUE(base::test::RunUntil([&] { return greeting_count_ >= 3; }));
  EXPECT_EQ(1, observer.circuit_established_count());
  EXPECT_FALSE(TorLauncherFactory::GetInstance()->IsTorConnected());
}

// The custom proxy is dropped while the check's result is on its way to the
// UI thread: the result must be dropped, not handled without a custom proxy.
IN_PROC_BROWSER_TEST_F(TorCustomProxyBrowserTest,
                       CheckResultAfterKillTorProcessIsDropped) {
  // Posted from the IO thread before the proxy replies, so it reaches the UI
  // thread ahead of the check's result.
  base::test::TestFuture<void> killed;
  base::test::TestFuture<void> hook_set;
  proxy_.AsyncCall(&FakeSocks5Proxy::RunBeforeNextGreetingReply)
      .WithArgs(base::BindPostTask(
          base::SequencedTaskRunner::GetCurrentDefault(),
          base::BindOnce(
              [](base::OnceClosure done) {
                TorLauncherFactory::GetInstance()->KillTorProcess();
                std::move(done).Run();
              },
              killed.GetCallback())))
      .Then(hook_set.GetCallback());
  ASSERT_TRUE(hook_set.Wait());

  CircuitObserver observer;
  ConnectToFakeProxy();
  ASSERT_TRUE(killed.Wait());

  // KillTorProcess() posted the checker's deletion to the IO thread. Once a
  // later IO task has run, any result the checker posted to the UI thread is
  // queued ahead of this reply.
  base::test::TestFuture<void> flushed;
  content::GetIOThreadTaskRunner({})->PostTaskAndReply(
      FROM_HERE, base::DoNothing(), flushed.GetCallback());
  ASSERT_TRUE(flushed.Wait());

  EXPECT_EQ(0, observer.circuit_established_count());
  EXPECT_FALSE(TorLauncherFactory::GetInstance()->IsTorConnected());
  EXPECT_TRUE(TorLauncherFactory::GetInstance()->GetTorProxyURI().empty());
}
