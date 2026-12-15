/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/shared/app_base.h"

#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/run_loop.h"
#include "base/task/bind_post_task.h"
#include "base/task/single_thread_task_executor.h"
#include "brave/components/brave_vpn/app/v2/shared/shutdown_handlers.h"

namespace brave_vpn::v2 {

AppBase::AppBase(base::MessagePumpType pump_type) : pump_type_(pump_type) {}

AppBase::~AppBase() = default;

int AppBase::Run() {
  CHECK(!main_runner_) << "Run() must be called exactly once";

  base::SingleThreadTaskExecutor main_task_executor(pump_type_);
  main_runner_ = base::SingleThreadTaskRunner::GetCurrentDefault();
  weak_this_ = weak_factory_.GetWeakPtr();

  base::RunLoop run_loop;
  quit_closure_ = run_loop.QuitClosure();

  // The handlers may fire on a background thread at any moment, including while
  // Run() is unwinding or after |this| is gone. The callback only posts to the
  // main thread and binds a WeakPtr: a late post is either dropped or a no-op.
  ShutdownHandlers shutdown_handlers(base::BindPostTask(
      main_runner_, base::BindOnce(&AppBase::ExecuteShutdown, weak_this_)));
  if (!shutdown_handlers.Install()) {
    VLOG(1) << "Shutdown handlers not installed";
  }

  const int exit_code = RunMainLoop(base::BindOnce(
      [](base::RunLoop* loop) { loop->Run(); }, base::Unretained(&run_loop)));
  quit_closure_.Reset();

  shutdown_handlers.SignalShutdownComplete();
  return exit_code;
}

void AppBase::Shutdown() {
  CHECK(main_runner_) << "Shutdown() called before Run()";
  if (main_runner_->RunsTasksInCurrentSequence()) {
    ExecuteShutdown();
  } else {
    main_runner_->PostTask(
        FROM_HERE, base::BindOnce(&AppBase::ExecuteShutdown, weak_this_));
  }
}

void AppBase::ExecuteShutdown() {
  CHECK(main_runner_->RunsTasksInCurrentSequence());

  // A Quit() that lands before the loop starts makes RunLoop::Run() return
  // immediately, so a request that races app initialization is not lost.
  if (quit_closure_) {
    VLOG(1) << "Shutdown requested";
    std::move(quit_closure_).Run();
  }
}

}  // namespace brave_vpn::v2
