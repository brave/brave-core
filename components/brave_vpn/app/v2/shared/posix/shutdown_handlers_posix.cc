/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Modeled on chrome/browser/shutdown_signal_handlers_posix.cc: the signal
// handler only performs async-signal-safe work (it writes one byte to a
// self-pipe); a dedicated detector thread blocks on the read end and invokes
// the shutdown callback from a normal thread context.

#include "brave/components/brave_vpn/app/v2/shared/shutdown_handlers.h"

#include <errno.h>
#include <signal.h>
#include <unistd.h>

#include <utility>

#include "base/check.h"
#include "base/check_op.h"
#include "base/debug/leak_annotations.h"
#include "base/files/file_util.h"
#include "base/functional/callback.h"
#include "base/memory/self_deleting.h"
#include "base/posix/eintr_wrapper.h"
#include "base/threading/platform_thread.h"

namespace brave_vpn::v2 {
namespace {
// The self-pipe. The write end is used from the signal handler, so it must be
// fully set up before the handlers are installed.
// Unlike chrome/browser/shutdown_signal_handlers_posix.cc, we keep no
// g_pipe_pid guard: child processes are only launched via
// base::LaunchProcess(), which never runs the handler in the child. On Linux it
// blocks all signals across fork() and resets their handlers to the defaults
// before exec(); on macOS it uses posix_spawn(), which has no fork/exec window.
int g_shutdown_pipe_read_fd = -1;
int g_shutdown_pipe_write_fd = -1;

// Blocks on the read end of the self-pipe on a dedicated background thread and
// runs the shutdown callback when the signal handler writes to it. Created
// non-joinable and deletes itself when done, Chromium-style.
class ShutdownDetector : public base::PlatformThread::Delegate,
                         public base::SelfDeleting {
 public:
  ShutdownDetector(int shutdown_fd,
                   base::OnceClosure shutdown_callback,
                   base::SelfDeletingPassKey key)
      : SelfDeleting(key),
        shutdown_fd_(shutdown_fd),
        shutdown_callback_(std::move(shutdown_callback)) {
    CHECK_NE(shutdown_fd_, -1);
    CHECK(shutdown_callback_);
  }

  ShutdownDetector(const ShutdownDetector&) = delete;
  ShutdownDetector& operator=(const ShutdownDetector&) = delete;

  void ThreadMain() override {
    base::PlatformThread::SetName("VpnShutdownDetector");

    // The wakeup_byte value is irrelevant; a successful read means "shut down".
    if (char wakeup_byte{}; HANDLE_EINTR(read(shutdown_fd_, &wakeup_byte,
                                              sizeof(wakeup_byte))) > 0) {
      std::move(shutdown_callback_).Run();
    }
    delete this;
  }

 private:
  ~ShutdownDetector() override = default;

  const int shutdown_fd_;
  base::OnceClosure shutdown_callback_;
};

void GracefulShutdownHandler(int sig) {
  // sigaction() and write() may clobber errno of whatever thread this handler
  // interrupted; restore it before returning.
  const int saved_errno = errno;

  // Reinstall the default handler. We had one shot at graceful shutdown.
  // Note this restores only the signal that fired, so the "second signal
  // force-kills a hung shutdown" behavior is per-signal (e.g. SIGINT then
  // SIGTERM will not force-kill). Windows makes it process-wide via
  // g_shutdown_requested.
  struct sigaction action = {};
  action.sa_handler = SIG_DFL;
  RAW_CHECK(sigaction(sig, &action, nullptr) == 0);

  RAW_CHECK(g_shutdown_pipe_write_fd != -1);
  RAW_CHECK(g_shutdown_pipe_read_fd != -1);

  const char wakeup_byte{};
  const ssize_t rv = HANDLE_EINTR(
      write(g_shutdown_pipe_write_fd, &wakeup_byte, sizeof(wakeup_byte)));
  RAW_CHECK(rv == static_cast<ssize_t>(sizeof(wakeup_byte)));

  errno = saved_errno;
}

}  // namespace

bool ShutdownHandlers::Install() {
  CHECK(!installed_);
  installed_ = true;

  int pipefd[2];
  PCHECK(pipe(pipefd) == 0);
  PCHECK(base::SetCloseOnExec(pipefd[0]));
  PCHECK(base::SetCloseOnExec(pipefd[1]));
  g_shutdown_pipe_read_fd = pipefd[0];
  g_shutdown_pipe_write_fd = pipefd[1];

  // Deletes itself once the pipe is signaled or closed.
  auto* detector = base::MakeSelfDeleting<ShutdownDetector>(
      g_shutdown_pipe_read_fd, std::move(shutdown_callback_));
  // PlatformThread does not delete its delegate.
  ANNOTATE_LEAKING_OBJECT_PTR(detector);
  CHECK(base::PlatformThread::CreateNonJoinable(0, detector));

  struct sigaction action = {};
  action.sa_handler = &GracefulShutdownHandler;
  sigemptyset(&action.sa_mask);

  // Restart interruptible syscalls on other threads instead of failing them
  // with EINTR.
  action.sa_flags = SA_RESTART;

  // Order of signal installation is arbitrary, but if changed, make sure unit
  // tests are updated to match, since they currently rely on the last
  // registered signal being SIGHUP.
  PCHECK(sigaction(SIGINT, &action, nullptr) == 0);
  PCHECK(sigaction(SIGTERM, &action, nullptr) == 0);
  PCHECK(sigaction(SIGHUP, &action, nullptr) == 0);
  return true;
}

void ShutdownHandlers::SignalShutdownComplete() {
  // No-op on POSIX: the signal handler never blocks awaiting shutdown.
}

void ShutdownHandlers::Uninstall() {
  struct sigaction action = {};
  action.sa_handler = SIG_DFL;
  sigemptyset(&action.sa_mask);
  PCHECK(sigaction(SIGINT, &action, nullptr) == 0);
  PCHECK(sigaction(SIGTERM, &action, nullptr) == 0);
  PCHECK(sigaction(SIGHUP, &action, nullptr) == 0);

  // The pipe fds and the detector thread are intentionally leaked: a signal
  // delivered concurrently with this teardown may still be writing to the
  // pipe, and the detector thread may be blocked in read(). Both are
  // reclaimed by the OS at process exit, which mirrors Chromium, where the
  // equivalent handlers are never uninstalled at all.
}

}  // namespace brave_vpn::v2
