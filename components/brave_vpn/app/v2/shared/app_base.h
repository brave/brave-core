/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_APP_BASE_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_APP_BASE_H_

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/message_loop/message_pump_type.h"
#include "base/task/single_thread_task_runner.h"

namespace brave_vpn::v2 {

// Main-loop scaffolding shared by the VPN agent and helper processes. Owns the
// task executor and run loop of the thread that calls Run(), installs
// ShutdownHandlers, and funnels every external termination request (POSIX
// signals, Windows console control events, and Mojo Shutdown()/disconnect or
// SCM stop) into a single graceful shutdown path.
class AppBase {
 public:
  AppBase(const AppBase&) = delete;
  AppBase& operator=(const AppBase&) = delete;
  virtual ~AppBase();

  // Runs the application on the calling thread and returns its exit code. Must
  // be called exactly once. The calling thread becomes the "main thread" for
  // any subsequent calls.
  int Run();

  // Requests a graceful shutdown. Idempotent and safe to call from any thread
  // once Run() has started. Calls that arrive after Run() has returned, or
  // after |this| is destroyed on the main thread, are dropped.
  void Shutdown();

 protected:
  explicit AppBase(base::MessagePumpType pump_type);

  // Called by Run() on the main thread once the task executor exists and the
  // shutdown handlers are installed. Implementations set up their state, run
  // |run_until_shutdown| exactly once (it returns after Shutdown()), tear their
  // state down and return the exit code. Returning without running it is
  // acceptable for early failures.
  virtual int RunMainLoop(base::OnceClosure run_until_shutdown) = 0;

 private:
  // Runs on the main thread only.
  void ExecuteShutdown();

  const base::MessagePumpType pump_type_;
  scoped_refptr<base::SingleThreadTaskRunner> main_runner_;
  base::WeakPtr<AppBase> weak_this_;
  base::OnceClosure quit_closure_;
  base::WeakPtrFactory<AppBase> weak_factory_{this};
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_APP_BASE_H_
