/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/agent/agent_app.h"

#include <memory>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/message_loop/message_pump_type.h"
#include "base/power_monitor/power_monitor.h"
#include "base/power_monitor/power_monitor_source.h"
#include "base/scoped_observation.h"
#include "base/strings/utf_ostream_operators.h"
#include "base/threading/thread.h"
#include "brave/components/brave_vpn/app/v2/agent/agent_endpoint_impl.h"
#include "brave/components/brave_vpn/app/v2/agent/browser_registry.h"
#include "brave/components/brave_vpn/app/v2/agent/connection_api.h"
#include "brave/components/brave_vpn/app/v2/agent/connection_api_simulator.h"
#include "brave/components/brave_vpn/app/v2/agent/connection_manager.h"
#include "brave/components/brave_vpn/app/v2/agent/helper_client.h"
#include "brave/components/brave_vpn/common/v2/agent_utils.h"
#include "components/power_monitor/make_power_monitor_device_source.h"
#include "mojo/core/embedder/configuration.h"
#include "mojo/core/embedder/embedder.h"
#include "mojo/core/embedder/scoped_ipc_support.h"
#include "net/base/network_change_notifier.h"

namespace brave_vpn::v2 {
namespace {
constexpr char kMojoIpcThreadName[] = "MojoIPC";

std::unique_ptr<ConnectionApi> CreateConnectionApi(
    ConnectionApi::Delegate* delegate) {
  // TODO(https://github.com/brave/brave-browser/issues/54641)
  // Implement the creation of a concrete ConnectionApi instance.
  return std::make_unique<ConnectionApiSimulator>(delegate);
}
}  // namespace

AgentApp::AgentApp() : AppBase(base::MessagePumpType::UI) {}

AgentApp::~AgentApp() = default;

int AgentApp::RunMainLoop(base::OnceClosure run_until_shutdown) {
  const auto server_name = GetAgentServerName();
  if (!server_name) {
    return 1;  // Reason already logged. Non-zero so systemd/launchd sees it.
  }

  VLOG(1) << "Hello from the Brave VPN Agent: server name = " << *server_name;

  std::unique_ptr<net::NetworkChangeNotifier> network_change_notifier =
      net::NetworkChangeNotifier::CreateIfNeeded();

  base::PowerMonitor::GetInstance()->Initialize(MakePowerMonitorDeviceSource());

  // Shared by every browser session; must outlive BrowserRegistry, whose hosts
  // observe it.
  ConnectionManager connection_manager(
      base::BindRepeating(&CreateConnectionApi));
  {
    // Initialize Mojo on a separate thread.
    base::Thread ipc_thread(kMojoIpcThreadName);
    CHECK(ipc_thread.StartWithOptions(
        base::Thread::Options(base::MessagePumpType::IO, 0)));

    mojo::core::Init(mojo::core::Configuration{.is_broker_process = true});
    mojo::core::ScopedIPCSupport ipc_support(
        ipc_thread.task_runner(),
        mojo::core::ScopedIPCSupport::ShutdownPolicy::CLEAN);

    // The connection to the helper, which the VPN tunnel depends on. The
    // connection manager follows it, and the agent connects right away rather
    // than on the first request, so that the helper is ready by then.
    AgentEndpointImpl agent_endpoint;
    HelperClient helper_client(&agent_endpoint);
    base::ScopedObservation<HelperClient, HelperClient::Observer>
        helper_observation(&connection_manager);
    helper_observation.Observe(&helper_client);
    helper_client.EnsureConnected();

    // Initialize the browser registry, which will manage the lifetime of
    // client browser instances and their associated Mojo connections.
    BrowserRegistry browser_registry{connection_manager, *server_name};

    std::move(run_until_shutdown).Run();
  }

  return 0;
}

}  // namespace brave_vpn::v2
