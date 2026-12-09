/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/shared/client_session_base.h"

#include <memory>
#include <utility>

#include "base/functional/callback.h"
#include "base/test/bind.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {
namespace {

// Running a handler from MakePipeDisconnectHandler() is what a pipe does when
// it closes, so these tests need no pipes.
class TestClientSession final : public ClientSessionBase {
 public:
  explicit TestClientSession(base::OnceClosure disconnect_handler)
      : ClientSessionBase(std::move(disconnect_handler)) {}

  using ClientSessionBase::MakePipeDisconnectHandler;
};

}  // namespace

TEST(ClientSessionBaseTest, EitherPipeClosingReportsDisconnect) {
  int report_count = 0;
  TestClientSession session(
      base::BindLambdaForTesting([&] { ++report_count; }));
  base::OnceClosure host_closed = session.MakePipeDisconnectHandler();
  base::OnceClosure endpoint_closed = session.MakePipeDisconnectHandler();
  EXPECT_EQ(0, report_count);

  std::move(endpoint_closed).Run();

  EXPECT_EQ(1, report_count);
}

// Both pipes closing must still report exactly once, since the report is what
// tears the session down. The handler here deliberately keeps the session
// alive, so the surviving pipe's handler really does run and find the report
// consumed.
TEST(ClientSessionBaseTest, ReportsDisconnectOnceWhenBothPipesClose) {
  int report_count = 0;
  TestClientSession session(
      base::BindLambdaForTesting([&] { ++report_count; }));
  base::OnceClosure host_closed = session.MakePipeDisconnectHandler();
  base::OnceClosure endpoint_closed = session.MakePipeDisconnectHandler();

  std::move(host_closed).Run();
  std::move(endpoint_closed).Run();

  EXPECT_EQ(1, report_count);
}

// The disconnect handler is allowed to destroy the session. Only one handler is
// made: the other pipe's handler would be destroyed along with the session.
TEST(ClientSessionBaseTest, DisconnectHandlerMayDestroyTheSession) {
  std::unique_ptr<TestClientSession> session;
  session = std::make_unique<TestClientSession>(
      base::BindLambdaForTesting([&] { session.reset(); }));
  base::OnceClosure host_closed = session->MakePipeDisconnectHandler();

  std::move(host_closed).Run();

  EXPECT_FALSE(session);
}

// The registry destroys sessions itself when a connection goes away, and must
// not get a report back for a session it is deleting.
TEST(ClientSessionBaseTest, DestructionDoesNotReportDisconnect) {
  int report_count = 0;
  auto session = std::make_unique<TestClientSession>(
      base::BindLambdaForTesting([&] { ++report_count; }));

  session.reset();

  EXPECT_EQ(0, report_count);
}

}  // namespace brave_vpn::v2
