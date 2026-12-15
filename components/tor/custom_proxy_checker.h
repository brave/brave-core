/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_TOR_CUSTOM_PROXY_CHECKER_H_
#define BRAVE_COMPONENTS_TOR_CUSTOM_PROXY_CHECKER_H_

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/threading/sequence_bound.h"
#include "base/time/time.h"

namespace net {
class IPEndPoint;
}  // namespace net

namespace tor {

// Checks that a SOCKS5 proxy is up: connects to it and completes the SOCKS5
// method negotiation (RFC 1928, section 3), offering only username/password
// authentication (RFC 1929). Tor windows send per-site credentials with every
// request, and Tor builds a separate circuit for each set, so a proxy that
// refuses the method can't serve them. Nothing is sent through the proxy.
//
// The check runs on the browser IO thread, whose IO message loop the socket
// needs. Destroying the checker cancels it: the socket closes, and `callback`
// never runs afterwards, even if the result was already on its way.
class CustomProxyChecker {
 public:
  using ResultCallback = base::OnceCallback<void(bool success)>;

  // How long the whole check may take before it fails.
  static constexpr base::TimeDelta kTimeout = base::Seconds(10);

  // Starts checking the proxy at `endpoint`. `callback` runs at most once, on
  // the constructing sequence, with true if the proxy accepted
  // username/password authentication.
  CustomProxyChecker(const net::IPEndPoint& endpoint, ResultCallback callback);
  CustomProxyChecker(const CustomProxyChecker&) = delete;
  CustomProxyChecker& operator=(const CustomProxyChecker&) = delete;
  ~CustomProxyChecker();

 private:
  // Talks to the proxy on the IO thread.
  class Core;

  void OnResult(bool success);

  ResultCallback callback_;
  base::SequenceBound<Core> core_;

  SEQUENCE_CHECKER(sequence_checker_);

  base::WeakPtrFactory<CustomProxyChecker> weak_ptr_factory_{this};
};

}  // namespace tor

#endif  // BRAVE_COMPONENTS_TOR_CUSTOM_PROXY_CHECKER_H_
