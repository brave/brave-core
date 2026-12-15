/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/containers/unique_ptr_adapters.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/sequence_checker.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/threading/sequence_bound.h"
#include "base/time/time.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/tor/test/tor_test_utils.h"
#include "brave/browser/tor/tor_profile_manager.h"
#include "brave/browser/tor/tor_profile_service_factory.h"
#include "brave/components/tor/brave_tor_client_updater.h"
#include "brave/components/tor/brave_tor_pluggable_transport_updater.h"
#include "brave/components/tor/constants.h"
#include "brave/components/tor/pref_names.h"
#include "brave/components/tor/tor_launcher_factory.h"
#include "brave/components/tor/tor_launcher_observer.h"
#include "brave/components/tor/tor_utils.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/crx_file/id_util.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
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
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace {

constexpr char kOnionHost[] =
    "bbcnewsd73hkzno2ini43t4gblxvycyac5aw4gnv7t2rccijh7745uqd.onion";

// A SOCKS5 proxy (RFC 1928, RFC 1929) that accepts any credentials, records
// the host and SOCKS username of every CONNECT request, and then fails it.
// Lives on the IO thread; own it with base::SequenceBound.
class FakeSocks5Proxy {
 public:
  using ConnectCallback =
      base::RepeatingCallback<void(const std::string& host,
                                   const std::string& username)>;

  FakeSocks5Proxy(base::RepeatingClosure on_greeting,
                  ConnectCallback on_connect_request)
      : on_greeting_(std::move(on_greeting)),
        on_connect_request_(std::move(on_connect_request)) {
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
    enum class State { kGreeting, kAuth, kRequest };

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

    // Handles every complete message in `received_`, then reads again unless
    // the connection is done.
    void Parse() {
      while (true) {
        switch (state_) {
          case State::kGreeting: {
            if (received_.size() < 2 ||
                received_.size() < 2u + static_cast<uint8_t>(received_[1])) {
              return Read();
            }
            const std::string methods =
                received_.substr(2, static_cast<uint8_t>(received_[1]));
            received_.erase(0, 2 + methods.size());
            proxy_->on_greeting_.Run();
            if (proxy_->before_greeting_reply_) {
              std::move(proxy_->before_greeting_reply_).Run();
            }
            if (proxy_->refuse_greetings_) {
              Write(std::string({'\x05', '\xff'}));
              return;
            }
            const bool auth = methods.contains('\x02');
            Write(std::string({'\x05', auth ? '\x02' : '\x00'}));
            state_ = auth ? State::kAuth : State::kRequest;
            break;
          }
          case State::kAuth: {
            if (received_.size() < 2) {
              return Read();
            }
            const size_t username_size = static_cast<uint8_t>(received_[1]);
            if (received_.size() < 3 + username_size) {
              return Read();
            }
            const size_t password_size =
                static_cast<uint8_t>(received_[2 + username_size]);
            if (received_.size() < 3 + username_size + password_size) {
              return Read();
            }
            username_ = received_.substr(2, username_size);
            received_.erase(0, 3 + username_size + password_size);
            Write(std::string({'\x01', '\x00'}));
            state_ = State::kRequest;
            break;
          }
          case State::kRequest: {
            // Version, command, reserved, address type, then the address.
            if (received_.size() < 5) {
              return Read();
            }
            std::string host;
            const uint8_t address_type = static_cast<uint8_t>(received_[3]);
            if (address_type == 0x03) {
              const size_t host_size = static_cast<uint8_t>(received_[4]);
              if (received_.size() < 5 + host_size + 2) {
                return Read();
              }
              host = received_.substr(5, host_size);
            } else {
              const size_t address_size = address_type == 0x01 ? 4 : 16;
              if (received_.size() < 4 + address_size + 2) {
                return Read();
              }
              host = "<IP address>";
            }
            proxy_->on_connect_request_.Run(host, username_);
            // General SOCKS server failure.
            Write(std::string({'\x05', '\x01', '\x00', '\x01', '\x00', '\x00',
                               '\x00', '\x00', '\x00', '\x00'}));
            return;
          }
        }
      }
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
    // Empty unless the client authenticated.
    std::string username_;
    State state_ = State::kGreeting;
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
  ConnectCallback on_connect_request_;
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
    const auto ui_task_runner = base::SequencedTaskRunner::GetCurrentDefault();
    proxy_.emplace(
        content::GetIOThreadTaskRunner({}),
        base::BindPostTask(
            ui_task_runner,
            base::BindRepeating(&TorCustomProxyBrowserTest::OnGreeting,
                                base::Unretained(this))),
        base::BindPostTask(
            ui_task_runner,
            base::BindRepeating(&TorCustomProxyBrowserTest::OnConnectRequest,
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

  void OnConnectRequest(const std::string& host, const std::string& username) {
    connect_requests_.push_back(host);
    usernames_by_host_[host].insert(username);
  }

  void LoadInNewTab(BrowserWindowInterface* browser, const GURL& url) {
    chrome::AddTabAt(browser, url, /*index=*/-1, /*foreground=*/true);
  }

  void ConnectToFakeProxy() {
    TorLauncherFactory::GetInstance()->ConnectCustomProxy(proxy_endpoint_);
  }

  void SetCustomProxyToFakeProxy() {
    TorProfileServiceFactory::SetTorCustomProxy(
        proxy_endpoint_.ToStringWithoutPort(), proxy_endpoint_.port());
  }

  BrowserWindowInterface* OpenTorWindow() {
    return TorProfileManager::SwitchToTorProfile(browser()->GetProfile());
  }

  base::SequenceBound<FakeSocks5Proxy> proxy_;
  net::IPEndPoint proxy_endpoint_;
  int greeting_count_ = 0;
  std::vector<std::string> connect_requests_;
  std::map<std::string, std::set<std::string>> usernames_by_host_;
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

IN_PROC_BROWSER_TEST_F(TorCustomProxyBrowserTest,
                       TorWindowSendsOnionThroughCustomProxy) {
  SetCustomProxyToFakeProxy();

  CircuitObserver observer;
  BrowserWindowInterface* tor_browser = OpenTorWindow();
  ASSERT_TRUE(tor_browser);
  EXPECT_TRUE(observer.circuit_established().Get());

  auto* launcher = TorLauncherFactory::GetInstance();
  EXPECT_TRUE(launcher->IsTorConnected());
  EXPECT_EQ("socks5://" + proxy_endpoint_.ToString(),
            launcher->GetTorProxyURI());
  // The bundled Tor is never started.
  EXPECT_LT(launcher->GetTorPid(), 0);

  content::WebContents* web_contents =
      tor_browser->GetTabStripModel()->GetActiveWebContents();
  web_contents->GetController().LoadURL(
      GURL(std::string("http://") + kOnionHost + "/"), content::Referrer(),
      ui::PAGE_TRANSITION_TYPED, std::string());
  // The proxy, not the browser, resolves the .onion name.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return std::ranges::contains(connect_requests_, kOnionHost); }));
}

IN_PROC_BROWSER_TEST_F(TorCustomProxyBrowserTest,
                       SitesGetSeparateCredentialsThroughCustomProxy) {
  constexpr char kOtherOnionHost[] =
      "duckduckgogg42xjoc72x3sjasowoarfbgcmvfimaftt6twagswzczad.onion";
  SetCustomProxyToFakeProxy();

  CircuitObserver observer;
  BrowserWindowInterface* tor_browser = OpenTorWindow();
  ASSERT_TRUE(tor_browser);
  ASSERT_TRUE(observer.circuit_established().Get());

  LoadInNewTab(tor_browser, GURL(std::string("http://") + kOnionHost + "/"));
  LoadInNewTab(tor_browser,
               GURL(std::string("http://") + kOtherOnionHost + "/"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return usernames_by_host_.contains(kOnionHost) &&
           usernames_by_host_.contains(kOtherOnionHost);
  }));

  // Tor builds a separate circuit for each SOCKS username and password, so
  // each site must authenticate, and with a username of its own.
  const std::set<std::string>& first = usernames_by_host_[kOnionHost];
  const std::set<std::string>& second = usernames_by_host_[kOtherOnionHost];
  ASSERT_EQ(1u, first.size());
  ASSERT_EQ(1u, second.size());
  EXPECT_FALSE(first.begin()->empty());
  EXPECT_FALSE(second.begin()->empty());
  EXPECT_NE(*first.begin(), *second.begin());
}

// A custom proxy replaces the bundled Tor, so neither the Tor client nor its
// pluggable transports are registered for download, even with bridges set.
IN_PROC_BROWSER_TEST_F(TorCustomProxyBrowserTest,
                       CustomProxyRegistersNoTorComponent) {
  tor::BridgesConfig bridges;
  bridges.use_bridges = tor::BridgesConfig::Usage::kBuiltIn;
  TorProfileServiceFactory::SetTorBridgesConfig(bridges);
  SetCustomProxyToFakeProxy();

  CircuitObserver observer;
  ASSERT_TRUE(OpenTorWindow());
  ASSERT_TRUE(observer.circuit_established().Get());

  EXPECT_FALSE(
      g_brave_browser_process->tor_client_updater()->IsRegisteredForTesting());
  EXPECT_FALSE(g_brave_browser_process->tor_pluggable_transport_updater()
                   ->IsRegisteredForTesting());
  // Nor are the built-in bridges fetched; starting the fetch stamps this pref.
  EXPECT_TRUE(g_browser_process->local_state()
                  ->GetTime(tor::prefs::kBuiltinBridgesRequestTime)
                  .is_null());
}

// Browser tests disable component updates, which keeps the Tor client from
// ever becoming ready; this fixture turns them back on.
class TorCustomProxyComponentBrowserTest : public TorCustomProxyBrowserTest {
 protected:
  void SetUpDefaultCommandLine(base::CommandLine* command_line) override {
    TorCustomProxyBrowserTest::SetUpDefaultCommandLine(command_line);
    command_line->RemoveSwitch(switches::kDisableComponentUpdate);
  }
};

class ExecutableReadyObserver : public tor::BraveTorClientUpdater::Observer {
 public:
  explicit ExecutableReadyObserver(tor::BraveTorClientUpdater* updater) {
    observation_.Observe(updater);
  }

  base::test::TestFuture<base::FilePath>& executable() { return executable_; }

 private:
  // tor::BraveTorClientUpdater::Observer:
  void OnExecutableReady(const base::FilePath& path) override {
    executable_.SetValue(path);
  }

  base::test::TestFuture<base::FilePath> executable_;
  base::ScopedObservation<tor::BraveTorClientUpdater,
                          tor::BraveTorClientUpdater::Observer>
      observation_{this};
};

// A Tor client registered before the switch to a custom proxy can still
// become ready; that must not launch the bundled Tor in its place.
IN_PROC_BROWSER_TEST_F(TorCustomProxyComponentBrowserTest,
                       ReadyTorClientDoesNotReplaceCustomProxy) {
  SetCustomProxyToFakeProxy();
  CircuitObserver observer;
  ASSERT_TRUE(OpenTorWindow());
  ASSERT_TRUE(observer.circuit_established().Get());

  ASSERT_NO_FATAL_FAILURE(
      tor::test::DownloadTorComponent(crx_file::id_util::GenerateIdFromHash(
          tor::kTorClientComponentPublicKeySHA256)));
  auto* tor_client_updater = g_brave_browser_process->tor_client_updater();
  // Registered after the Tor window's service, so it hears about the
  // executable once that service has.
  ExecutableReadyObserver ready(tor_client_updater);
  tor_client_updater->Register();
  ASSERT_FALSE(ready.executable().Get().empty());

  auto* launcher = TorLauncherFactory::GetInstance();
  EXPECT_TRUE(launcher->IsTorConnected());
  EXPECT_EQ("socks5://" + proxy_endpoint_.ToString(),
            launcher->GetTorProxyURI());
}

IN_PROC_BROWSER_TEST_F(TorCustomProxyBrowserTest,
                       ChangingCustomProxyClosesTorWindows) {
  BrowserWindowInterface* tor_browser = OpenTorWindow();
  ASSERT_TRUE(tor_browser);
  ui_test_utils::BrowserDestroyedObserver destroyed(tor_browser);

  SetCustomProxyToFakeProxy();
  destroyed.Wait();
  EXPECT_EQ(proxy_endpoint_.ToStringWithoutPort(),
            TorProfileServiceFactory::GetTorCustomProxyAddress());
  EXPECT_EQ(proxy_endpoint_.port(),
            TorProfileServiceFactory::GetTorCustomProxyPort());
}
