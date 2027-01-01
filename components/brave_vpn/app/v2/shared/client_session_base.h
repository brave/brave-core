/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_CLIENT_SESSION_BASE_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_CLIENT_SESSION_BASE_H_

#include "base/functional/callback.h"

namespace brave_vpn::v2 {

// Server-side session for one authenticated client. Subclasses own the
// session's pipes and install MakePipeDisconnectHandler() on each of them.
class ClientSessionBase {
 public:
  ClientSessionBase(const ClientSessionBase&) = delete;
  ClientSessionBase& operator=(const ClientSessionBase&) = delete;

  virtual ~ClientSessionBase();

 protected:
  // |disconnect_handler| runs if either pipe gets dropped while keeping the
  // connection open, and is allowed to destroy this object.
  explicit ClientSessionBase(base::OnceClosure disconnect_handler);

  // Returns the handler for one of the subclass's own pipes. It holds this
  // object unretained, which is safe because a pipe's handler is destroyed
  // along with the pipe.
  base::OnceClosure MakePipeDisconnectHandler();

 private:
  // Runs the disconnect handler the first time either pipe closes. Both pipes
  // share one handler because the session is only useful while both are up: a
  // client that drops its endpoint can no longer be called back, and one that
  // drops the host can no longer call in.
  void OnPipeDisconnected();

  base::OnceClosure disconnect_handler_;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_CLIENT_SESSION_BASE_H_
