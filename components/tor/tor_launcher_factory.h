/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_TOR_TOR_LAUNCHER_FACTORY_H_
#define BRAVE_COMPONENTS_TOR_TOR_LAUNCHER_FACTORY_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "brave/components/services/tor/public/interfaces/tor.mojom.h"
#include "brave/components/tor/tor_control.h"
#include "brave/components/tor/tor_utils.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/base/ip_endpoint.h"

namespace base {
template <typename T>
class NoDestructor;
class SequencedTaskRunner;
struct OnTaskRunnerDeleter;
}  // namespace base

namespace tor {
class CustomProxyChecker;
}  // namespace tor

class MockTorLauncherFactory;
class TorLauncherObserver;

class TorLauncherFactory : public tor::TorControl::Delegate {
 public:
  using GetLogCallback = base::OnceCallback<void(bool, const std::string&)>;

  TorLauncherFactory(const TorLauncherFactory&) = delete;
  TorLauncherFactory& operator=(const TorLauncherFactory&) = delete;

  static TorLauncherFactory* GetInstance();
  static void SetTorLauncherFactoryForTesting(TorLauncherFactory*);
  // Overrides how long an unreachable custom proxy waits before it is checked
  // again; std::nullopt restores the default.
  static void SetCustomProxyRetryDelayForTesting(
      std::optional<base::TimeDelta> delay);

  virtual void Init();
  virtual void LaunchTorProcess(const tor::mojom::TorConfig& config);
  // Uses the user's own Tor SOCKS proxy at `endpoint` instead of launching
  // the bundled Tor process. Observers see the proxy URI and an established
  // circuit once the proxy accepts SOCKS5 username/password authentication,
  // and the check is retried until it does. Connecting to the proxy already in
  // use does nothing. KillTorProcess() and LaunchTorProcess() stop using it.
  virtual void ConnectCustomProxy(const net::IPEndPoint& endpoint);
  virtual void KillTorProcess();
  virtual int64_t GetTorPid() const;
  virtual bool IsTorConnected() const;
  virtual std::string GetTorProxyURI() const;
  virtual std::string GetTorVersion() const;
  virtual void GetTorLog(GetLogCallback);
  virtual void SetupPluggableTransport(const base::FilePath& snowflake,
                                       const base::FilePath& obfs4);
  virtual void SetupBridges(tor::BridgesConfig bridges_config);

  void AddObserver(TorLauncherObserver* observer);
  void RemoveObserver(TorLauncherObserver* observer);

  // tor::TorControl::Delegate
  void OnTorControlReady() override;
  void OnTorControlClosed(bool was_running) override;
  void OnTorEvent(tor::TorControlEvent event,
                  const std::string& initial,
                  const std::map<std::string, std::string>& extra) override;
  void OnTorRawCmd(const std::string& cmd) override;
  void OnTorRawAsync(const std::string& status,
                     const std::string& line) override;
  void OnTorRawMid(const std::string& status, const std::string& line) override;
  void OnTorRawEnd(const std::string& status, const std::string& line) override;
  base::WeakPtr<tor::TorControl::Delegate> AsWeakPtr() override;

 private:
  friend base::NoDestructor<TorLauncherFactory>;
  friend class MockTorLauncherFactory;

  TorLauncherFactory();
  ~TorLauncherFactory() override;

  void OnTorControlPrerequisitesReady(int64_t pid,
                                      bool ready,
                                      std::vector<uint8_t> cookie,
                                      int port);

  void OnTorLauncherCrashed();
  void OnTorCrashed(int64_t pid);
  void OnTorLaunched(bool result, int64_t pid);

  void GotVersion(bool error, const std::string& version);
  void GotSOCKSListeners(bool error, const std::vector<std::string>& listeners);
  void GotCircuitEstablished(bool error, bool established);

  void CheckCustomProxy();
  void OnCustomProxyChecked(bool success);

  void LaunchTorInternal();
  void RelaunchTor();
  void DelayedRelaunchTor();

  bool is_starting_;
  bool is_connected_;

  mojo::Remote<tor::mojom::TorLauncher> tor_launcher_;

  std::string tor_proxy_uri_;
  std::string tor_version_;

  std::string tor_log_;

  int64_t tor_pid_;

  tor::mojom::TorConfig config_;
  // The watch path from the tor client. This value is static for the user.
  const base::FilePath tor_watch_path_;

  base::ObserverList<TorLauncherObserver> observers_;

  std::unique_ptr<tor::TorControl, base::OnTaskRunnerDeleter> control_;

  SEQUENCE_CHECKER(sequence_checker_);

  struct InitializationMessage {
    std::string percentage;
    std::string summary;
  };
  std::optional<InitializationMessage> last_init_message_;

  // Set while Tor windows use the user's own proxy instead of the bundled Tor.
  std::optional<net::IPEndPoint> custom_proxy_;
  std::unique_ptr<tor::CustomProxyChecker> custom_proxy_checker_;
  base::OneShotTimer custom_proxy_retry_timer_;
  // Whether observers were told the custom proxy is unreachable.
  bool custom_proxy_failure_notified_ = false;
  base::WeakPtrFactory<TorLauncherFactory> weak_ptr_factory_{this};
};

#endif  // BRAVE_COMPONENTS_TOR_TOR_LAUNCHER_FACTORY_H_
