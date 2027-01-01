/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/helper_app.h"

#include <utility>

#include "base/check.h"
#include "base/logging.h"
#include "base/message_loop/message_pump_type.h"
#include "base/strings/utf_ostream_operators.h"
#include "base/threading/thread.h"
#include "brave/components/brave_vpn/app/v2/helper/agent_registry.h"
#include "brave/components/brave_vpn/app/v2/shared/helper_utils.h"
#include "build/build_config.h"
#include "mojo/core/embedder/configuration.h"
#include "mojo/core/embedder/embedder.h"
#include "mojo/core/embedder/scoped_ipc_support.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"

#if BUILDFLAG(IS_WIN)
#include "brave/components/brave_vpn/app/v2/helper/win/process_access_win.h"
#endif  // BUILDFLAG(IS_WIN)

namespace brave_vpn::v2 {
namespace {
constexpr char kMojoIpcThreadName[] = "MojoIPC";
}  // namespace

HelperApp::HelperApp() : AppBase(base::MessagePumpType::IO) {}

HelperApp::~HelperApp() = default;

int HelperApp::RunMainLoop(base::OnceClosure run_until_shutdown) {
#if BUILDFLAG(IS_WIN)
  // Agents cannot verify the helper without it, so there is no point serving.
  if (!AllowAgentsToQueryHelperProcess()) {
    return 1;  // Reason already logged.
  }
#endif  // BUILDFLAG(IS_WIN)

  const mojo::NamedPlatformChannel::ServerName server_name =
      GetHelperServerName();

  VLOG(1) << "Hello from the Brave VPN Helper: server name = " << server_name;

  {
    // Initialize Mojo on a separate thread.
    base::Thread ipc_thread(kMojoIpcThreadName);
    CHECK(ipc_thread.StartWithOptions(
        base::Thread::Options(base::MessagePumpType::IO, 0)));

    mojo::core::Init(mojo::core::Configuration{.is_broker_process = true});
    mojo::core::ScopedIPCSupport ipc_support(
        ipc_thread.task_runner(),
        mojo::core::ScopedIPCSupport::ShutdownPolicy::CLEAN);

    // Initialize the agent registry, which will manage the lifetime of
    // client agent instances and their associated Mojo connections.
    AgentRegistry agent_registry{server_name};

    std::move(run_until_shutdown).Run();
  }

  return 0;
}

}  // namespace brave_vpn::v2
