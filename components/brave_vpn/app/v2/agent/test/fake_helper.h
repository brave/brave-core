/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_TEST_FAKE_HELPER_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_TEST_FAKE_HELPER_H_

#include <stddef.h>

#include <atomic>
#include <optional>
#include <vector>

#include "base/memory/scoped_refptr.h"
#include "base/sequence_checker.h"
#include "base/task/sequenced_task_runner.h"
#include "base/thread_annotations.h"
#include "brave/components/brave_vpn/app/v2/agent/helper_client.h"
#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"
#include "brave/components/brave_vpn/common/v2/server_process_identity.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"
#include "mojo/public/cpp/platform/platform_handle.h"
#include "mojo/public/cpp/system/message_pipe.h"

namespace brave_vpn::v2 {

// The helper's AgentHost, which the agent calls through.
class FakeAgentHost : public mojom::AgentHost {
 public:
  FakeAgentHost();
  ~FakeAgentHost() override;

  FakeAgentHost(const FakeAgentHost&) = delete;
  FakeAgentHost& operator=(const FakeAgentHost&) = delete;
};

// FakeHelper simulates the helper's IPC server, in-process, accepting every
// handshake. The connector hands the client one end of an ordinary message pipe
// instead of connecting a channel and accepting an invitation, so the transport
// and the real verification of the helper are the parts this does not cover.
// The caller should construct this on the sequence the client will live on and
// call everything from there, except the knobs marked as read off-sequence.
class FakeHelper : public mojom::AgentHostProvider {
 public:
  FakeHelper();
  ~FakeHelper() override;

  FakeHelper(const FakeHelper&) = delete;
  FakeHelper& operator=(const FakeHelper&) = delete;

  // Callbacks to pass to HelperClient::CreateForTesting().
  HelperClient::ServerNameProvider GetServerNameProvider();
  HelperClient::Connector GetConnector();

  // Whether establishing the transport fails; "true" models a helper that is
  // not running. Read off-sequence.
  void set_transport_fails(bool fails) { transport_fails_.store(fails); }

  // What the client's verification of this helper answers. Defaults to
  // kAccepted. Read off-sequence.
  void set_identity_result(ServerProcessIdentity::VerificationResult result) {
    identity_result_.store(result);
  }

  // Closes everything: connections and sessions. Models the helper process
  // exiting.
  void CloseAllConnections();

  // Calls to Initialize() across all connections.
  int initialize_calls() const;

  // Calls to BindAgentHost() across all connections.
  int bind_agent_host_calls() const;

  // Sessions currently held: a number of accepted handshakes whose handles are
  // alive.
  size_t session_count() const;

 private:
  // Runs on a blocking sequence, like the production connector, so it touches
  // only the atomics and what it creates.
  std::optional<HelperClient::Transport> Connect(
      scoped_refptr<base::SequencedTaskRunner> helper_task_runner,
      const mojo::NamedPlatformChannel::ServerName& server_name);

  // Binds the provider to the helper's end of the pipe, back on the helper's
  // own sequence, since that is where mojo objects have to live.
  void BindProvider(mojo::ScopedMessagePipeHandle pipe);

  // mojom::AgentHostProvider:
  void Initialize(mojo::PlatformHandle identity_channel,
                  InitializeCallback callback) override;
  void BindAgentHost(mojo::PendingRemote<mojom::AgentEndpoint> agent_endpoint,
                     mojo::PendingReceiver<mojom::AgentHost> host,
                     BindAgentHostCallback callback) override;

  std::atomic<bool> transport_fails_{false};
  std::atomic<ServerProcessIdentity::VerificationResult> identity_result_{
      ServerProcessIdentity::VerificationResult::kAccepted};

  // Counts of how many times the corresponding methods have been called.
  int initialize_calls_ GUARDED_BY_CONTEXT(sequence_checker_) = 0;
  int bind_agent_host_calls_ GUARDED_BY_CONTEXT(sequence_checker_) = 0;

  mojo::ReceiverSet<mojom::AgentHostProvider> provider_receivers_
      GUARDED_BY_CONTEXT(sequence_checker_);
  std::vector<mojo::Remote<mojom::AgentEndpoint>> agent_endpoints_
      GUARDED_BY_CONTEXT(sequence_checker_);

  // Declared before the receivers so that it outlives them.
  FakeAgentHost agent_host_ GUARDED_BY_CONTEXT(sequence_checker_);
  mojo::ReceiverSet<mojom::AgentHost> host_receivers_
      GUARDED_BY_CONTEXT(sequence_checker_);

  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_TEST_FAKE_HELPER_H_
