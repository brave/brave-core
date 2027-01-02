/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/tor/custom_proxy_checker.h"

#include <array>
#include <cstdint>
#include <memory>
#include <utility>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/bind_post_task.h"
#include "base/timer/timer.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "net/base/address_list.h"
#include "net/base/io_buffer.h"
#include "net/base/ip_endpoint.h"
#include "net/base/net_errors.h"
#include "net/base/network_handle.h"
#include "net/log/net_log.h"
#include "net/log/net_log_source.h"
#include "net/socket/tcp_client_socket.h"
#include "net/traffic_annotation/network_traffic_annotation.h"

namespace tor {

namespace {

constexpr net::NetworkTrafficAnnotationTag kCustomProxyCheckAnnotation =
    net::DefineNetworkTrafficAnnotation("tor_custom_proxy_check", R"(
    semantics {
      sender: "Private browsing with Tor"
      description:
        "Checks that the Tor proxy the user configured for Private Windows "
        "with Tor is reachable, by completing the SOCKS5 method negotiation "
        "with it. Nothing is sent through the proxy."
      trigger:
        "When the user opens a Private Window with Tor while a custom Tor "
        "proxy is set, and again every few seconds while the proxy can't be "
        "reached."
      data: "The SOCKS5 greeting: protocol version and authentication methods."
      destination: OTHER
      destination_other:
        "The Tor SOCKS5 proxy the user set for Private Windows with Tor, on "
        "the loopback or local network."
    }
    policy {
      cookies_allowed: NO
      setting:
        "Clear the custom Tor proxy in the Tor section of "
        "brave://settings/privacy."
      policy_exception_justification: "Not implemented."
    })");

constexpr uint8_t kSocks5Version = 0x05;
constexpr uint8_t kAuthMethodsCount = 0x01;
constexpr uint8_t kUsernamePassword = 0x02;

// Version, number of methods, then the methods.
constexpr std::array<uint8_t, 3> kGreeting = {kSocks5Version, kAuthMethodsCount,
                                              kUsernamePassword};
// Version, then the method the proxy chose.
constexpr size_t kGreetingReplySize = 2;

}  // namespace

class CustomProxyChecker::Core {
 public:
  explicit Core(const net::IPEndPoint& endpoint) : endpoint_(endpoint) {
    DCHECK_CURRENTLY_ON(content::BrowserThread::IO);
  }
  Core(const Core&) = delete;
  Core& operator=(const Core&) = delete;
  ~Core() { DCHECK_CURRENTLY_ON(content::BrowserThread::IO); }

  void Check(ResultCallback callback);

 private:
  void OnConnected(int rv);
  void DoWrite();
  void OnWritten(int rv);
  void DoRead();
  void OnRead(int rv);
  void Finish(bool success);

  const net::IPEndPoint endpoint_;
  ResultCallback callback_;
  std::unique_ptr<net::TCPClientSocket> socket_;
  scoped_refptr<net::DrainableIOBuffer> write_buffer_;
  // `read_buffer_` drains `read_base_`, which keeps the whole reply.
  scoped_refptr<net::IOBufferWithSize> read_base_;
  scoped_refptr<net::DrainableIOBuffer> read_buffer_;
  base::OneShotTimer timeout_;

  base::WeakPtrFactory<Core> weak_ptr_factory_{this};
};

CustomProxyChecker::CustomProxyChecker(const net::IPEndPoint& endpoint,
                                       ResultCallback callback)
    : callback_(std::move(callback)),
      core_(content::GetIOThreadTaskRunner({}), endpoint) {
  // The result comes back through a WeakPtr to this checker, so destroying it
  // drops a result that is already posted to this sequence.
  core_.AsyncCall(&Core::Check)
      .WithArgs(base::BindPostTaskToCurrentDefault(base::BindOnce(
          &CustomProxyChecker::OnResult, weak_ptr_factory_.GetWeakPtr())));
}

CustomProxyChecker::~CustomProxyChecker() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
}

void CustomProxyChecker::OnResult(bool success) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  std::move(callback_).Run(success);
}

void CustomProxyChecker::Core::Check(ResultCallback callback) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::IO);
  CHECK(!callback_);
  CHECK(!socket_);
  callback_ = std::move(callback);

  timeout_.Start(FROM_HERE, kTimeout,
                 base::BindOnce(&Core::Finish, base::Unretained(this), false));

  socket_ = std::make_unique<net::TCPClientSocket>(
      net::AddressList(endpoint_), nullptr, nullptr, net::NetLog::Get(),
      net::NetLogSource(), net::handles::kInvalidNetworkHandle);
  const int rv = socket_->Connect(
      base::BindOnce(&Core::OnConnected, weak_ptr_factory_.GetWeakPtr()));
  if (rv != net::ERR_IO_PENDING) {
    OnConnected(rv);
  }
}

void CustomProxyChecker::Core::OnConnected(int rv) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::IO);
  if (rv != net::OK) {
    Finish(false);
    return;
  }
  write_buffer_ = base::MakeRefCounted<net::DrainableIOBuffer>(
      base::MakeRefCounted<net::VectorIOBuffer>(kGreeting), kGreeting.size());
  DoWrite();
}

void CustomProxyChecker::Core::DoWrite() {
  DCHECK_CURRENTLY_ON(content::BrowserThread::IO);
  const int rv = socket_->Write(
      write_buffer_.get(), write_buffer_->BytesRemaining(),
      base::BindOnce(&Core::OnWritten, weak_ptr_factory_.GetWeakPtr()),
      kCustomProxyCheckAnnotation);
  if (rv != net::ERR_IO_PENDING) {
    OnWritten(rv);
  }
}

void CustomProxyChecker::Core::OnWritten(int rv) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::IO);
  if (rv <= 0) {
    Finish(false);
    return;
  }
  write_buffer_->DidConsume(rv);
  if (write_buffer_->BytesRemaining() > 0) {
    DoWrite();
    return;
  }
  read_base_ = base::MakeRefCounted<net::IOBufferWithSize>(kGreetingReplySize);
  read_buffer_ = base::MakeRefCounted<net::DrainableIOBuffer>(
      read_base_, kGreetingReplySize);
  DoRead();
}

void CustomProxyChecker::Core::DoRead() {
  DCHECK_CURRENTLY_ON(content::BrowserThread::IO);
  const int rv = socket_->Read(
      read_buffer_.get(), read_buffer_->BytesRemaining(),
      base::BindOnce(&Core::OnRead, weak_ptr_factory_.GetWeakPtr()));
  if (rv != net::ERR_IO_PENDING) {
    OnRead(rv);
  }
}

void CustomProxyChecker::Core::OnRead(int rv) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::IO);
  if (rv <= 0) {
    Finish(false);
    return;
  }
  read_buffer_->DidConsume(rv);
  if (read_buffer_->BytesRemaining() > 0) {
    DoRead();
    return;
  }
  const base::span<const uint8_t> reply = read_base_->span();
  Finish(reply[0] == kSocks5Version && reply[1] == kUsernamePassword);
}

void CustomProxyChecker::Core::Finish(bool success) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::IO);
  // The timer and every socket callback stop with the first Finish().
  CHECK(callback_);
  timeout_.Stop();
  weak_ptr_factory_.InvalidateWeakPtrs();
  socket_.reset();
  std::move(callback_).Run(success);
}

}  // namespace tor
