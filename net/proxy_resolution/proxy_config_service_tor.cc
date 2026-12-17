/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/net/proxy_resolution/proxy_config_service_tor.h"

#include <stdlib.h>

#include <cstdint>
#include <map>
#include <optional>
#include <queue>
#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/containers/map_util.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "crypto/hash.h"
#include "crypto/random.h"
#include "net/base/host_port_pair.h"
#include "net/base/network_anonymization_key.h"
#include "net/base/proxy_chain.h"
#include "net/base/proxy_server.h"
#include "net/base/proxy_string_util.h"
#include "net/base/schemeful_site.h"
#include "net/proxy_resolution/proxy_config.h"
#include "net/proxy_resolution/proxy_config_service.h"
#include "net/proxy_resolution/proxy_config_with_annotation.h"
#include "net/proxy_resolution/proxy_info.h"
#include "net/proxy_resolution/proxy_resolution_service.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/scheme_host_port.h"

namespace net {

// Used to cache <username, password> of proxies
class TorProxyMap {
 public:
  TorProxyMap();
  TorProxyMap(const TorProxyMap&) = delete;
  TorProxyMap& operator=(const TorProxyMap&) = delete;
  ~TorProxyMap();
  std::string Get(const std::string& key);
  void Erase(const std::string& key);
  void MaybeExpire(const std::string& key, const base::Time& timestamp);
  size_t size() const;

 private:
  // Generate a new base 64-encoded 128 bit random tag
  static std::string GenerateNewPassword();
  // Clear expired entries in the queue from the map.
  void ClearExpiredEntries();
  std::map<std::string, std::pair<std::string, base::Time>> map_;
  std::priority_queue<std::pair<base::Time, std::string>,
                      std::vector<std::pair<base::Time, std::string>>,
                      std::greater<>>
      queue_;
  base::OneShotTimer timer_;
};

namespace {

constexpr NetworkTrafficAnnotationTag kTorProxyTrafficAnnotation =
    DefineNetworkTrafficAnnotation("proxy_config_tor", R"(
      semantics {
        sender: "Proxy Config Tor"
        description:
          "Establishing a connection through the tor proxy server"
        trigger:
          "Whenever a network request is made from a tor profile."
        data:
          "Proxy configuration."
        destination: OTHER
        destination_other:
          "The proxy server specified in the configuration."
      }
      policy {
        cookies_allowed: NO
        setting: "This feature cannot be disabled by settings."
        policy_exception_justification: "Not implemented."
      })");

std::map<ProxyResolutionService*, TorProxyMap>& GetTorProxyMaps() {
  static base::NoDestructor<std::map<ProxyResolutionService*, TorProxyMap>>
      tor_proxy_maps;
  return *tor_proxy_maps;
}

TorProxyMap* GetTorProxyMap(ProxyResolutionService* service) {
  return &GetTorProxyMaps()[service];
}

bool IsTorProxyConfig(const ProxyConfigWithAnnotation& config) {
  auto tag = config.traffic_annotation();
  // iterate through tor_proxy_map_ and remove any entries with
  // empty TorProxyMap (all entries have expired)
  // we do this here because the other methods are only called when
  // IsTorProxy is true so the last entry will never be deleted
  auto& tor_proxy_maps = GetTorProxyMaps();
  for (auto it = tor_proxy_maps.cbegin(); it != tor_proxy_maps.cend();) {
    if (it->second.size() == 0) {
      tor_proxy_maps.erase(it++);
    } else {
      ++it;
    }
  }

  return tag.unique_id_hash_code ==
         kTorProxyTrafficAnnotation.unique_id_hash_code;
}

std::string SiteHost(const SchemefulSite& site) {
  return std::string(GURL(site.Serialize()).host());
}

}  // namespace

// Non-anonymous helper to friend with SchemefulSite.
class TorCircuitSiteHelper {
 public:
  // Returns the SOCKS username that picks the Tor circuit for `site`.
  static std::string GetCircuitKey(const SchemefulSite& site) {
    std::string key = SiteHost(site);
    if (!key.empty()) {
      return key;
    }

    // A page sandboxed via `Content-Security-Policy: sandbox` has an opaque
    // origin, which serializes to "null". Use the site it came from, so it
    // shares that site's circuit.
    if (site.opaque()) {
      const url::SchemeHostPort& precursor =
          site.site_as_origin_.GetTupleOrPrecursorTupleIfOpaque();
      if (precursor.IsValid()) {
        key = SiteHost(SchemefulSite(precursor.GetURL()));
        if (!key.empty()) {
          return key;
        }
      }
    }

    // Otherwise key by the site itself (including the nonce of an opaque
    // site), so it never shares a circuit with unrelated sites. Copying the
    // site initializes the nonce, so the key is stable for this site.
    SchemefulSite site_copy(site);
    const std::optional<std::string> serialized =
        site_copy.SerializeWithNonce();
    if (!serialized) {
      return std::string();
    }
    return base::HexEncode(crypto::hash::Sha256(*serialized));
  }
};

namespace {

std::string AnonymizationKeyToString(const NetworkAnonymizationKey& key) {
  const std::optional<net::SchemefulSite>& schemeful_site =
      key.GetTopFrameSite();
  CHECK(schemeful_site.has_value());
  return TorCircuitSiteHelper::GetCircuitKey(*schemeful_site);
}

}  // namespace

constexpr int kTorPasswordLength = 16;
// Default tor circuit life time is 10 minutes
constexpr base::TimeDelta kTenMins = base::Minutes(10);

bool ProxyConfigServiceTor::bypass_tor_proxy_config_for_testing_ = false;

ProxyConfigServiceTor::ProxyConfigServiceTor() = default;

ProxyConfigServiceTor::ProxyConfigServiceTor(const std::string& proxy_uri) {
  UpdateProxyURI(proxy_uri);
}

ProxyConfigServiceTor::~ProxyConfigServiceTor() = default;

void ProxyConfigServiceTor::UpdateProxyURI(const std::string& uri) {
  ProxyServer proxy_server =
      net::ProxyUriToProxyServer(uri, ProxyServer::SCHEME_SOCKS5);
  DCHECK(proxy_server.is_valid());
  proxy_server_ = proxy_server;

  net::ProxyConfigWithAnnotation proxy_config;
  auto config_valid = GetLatestProxyConfig(&proxy_config);

  for (auto& observer : observers_)
    observer.OnProxyConfigChanged(proxy_config, config_valid);
}

// static
std::string ProxyConfigServiceTor::CircuitAnonymizationKey(const GURL& url) {
  // https://2019.www.torproject.org/projects/torbrowser/design/#privacy
  //
  //    For the purposes of the unlinkability requirements of this
  //    section as well as the descriptions in the implementation
  //    section, a URL bar origin means at least the second-level DNS
  //    name.  For example, for mail.google.com, the origin would be
  //    google.com.  Implementations MAY, at their option, restrict
  //    the URL bar origin to be the entire fully qualified domain
  //    name.
  //
  // In particular, we need not isolate by the scheme,
  // username/password, port, path, or query part of the URL.
  const net::SchemefulSite url_site(url);
  const auto network_anonymization_key =
      net::NetworkAnonymizationKey::CreateFromFrameSite(url_site, url_site);

  return AnonymizationKeyToString(network_anonymization_key);
}

void ProxyConfigServiceTor::SetNewTorCircuit(const GURL& url) {
  const HostPortPair old_host_port = proxy_server_.host_port_pair();
  const HostPortPair new_host_port(
      CircuitAnonymizationKey(url),
      base::NumberToString(
          base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds()),
      old_host_port.host(), old_host_port.port());
  proxy_server_ = ProxyServer(ProxyServer::SCHEME_SOCKS5, new_host_port);

  net::ProxyConfigWithAnnotation proxy_config;
  auto config_valid = GetLatestProxyConfig(&proxy_config);

  for (auto& observer : observers_)
    observer.OnProxyConfigChanged(proxy_config, config_valid);
}

// static
void ProxyConfigServiceTor::SetProxyAuthorization(
    const ProxyConfigWithAnnotation& config,
    const GURL& url,
    const NetworkAnonymizationKey& key,
    ProxyResolutionService* service,
    ProxyInfo* result) {
  if (!IsTorProxyConfig(config)) {
    return;
  }

  // Adding username & password to global sock://127.0.0.1:[port] config
  // without actually modifying it when resolving proxy for each url.
  std::string username = AnonymizationKeyToString(key);
  const auto& proxy_rules = config.value().proxy_rules();
  if (proxy_rules.empty() || proxy_rules.single_proxies.IsEmpty()) {
    return;
  }
  const net::ProxyChain& chain = proxy_rules.single_proxies.First();
  CHECK(chain.is_single_proxy());
  const net::ProxyServer& server = chain.GetProxyServer(/*chain_index=*/0);
  HostPortPair host_port_pair = server.host_port_pair();

  // Always set per-site credentials. Without them the request would use the
  // configured server's credentials and share one circuit with every other
  // such request. If no key could be derived, use a one-off username so the
  // request gets a circuit of its own.
  if (username.empty()) {
    username = base::HexEncode(crypto::RandBytesAsVector(kTorPasswordLength));
  }

  auto* map = GetTorProxyMap(service);
  if (host_port_pair.username() == username) {
    // password is a int64_t -> base::NumberToString in milliseconds
    int64_t time = 0;
    base::StringToInt64(host_port_pair.password(), &time);
    map->MaybeExpire(
        host_port_pair.username(),
        base::Time::FromDeltaSinceWindowsEpoch(base::Microseconds(time)));
  }
  host_port_pair.set_username(username);
  host_port_pair.set_password(map->Get(username));

  // Build the chain directly from the configured Tor SOCKS endpoint. Do not
  // serialize it to a proxy-rules string and parse it back: |username| is a
  // site host, and it can contain characters (',', ';', '=') that the
  // proxy-rules grammar treats as separators. Only the credentials differ
  // from the configured server, so the result is always exactly one SOCKS5
  // chain to the Tor endpoint and never DIRECT.
  result->UseProxyChain(
      ProxyChain(ProxyServer(ProxyServer::SCHEME_SOCKS5, host_port_pair)));
  result->set_traffic_annotation(
      MutableNetworkTrafficAnnotationTag(kTorProxyTrafficAnnotation));
}

// static
void ProxyConfigServiceTor::ClearProxyAuthorization(
    ProxyResolutionService* service) {
  GetTorProxyMaps().erase(service);
}

void ProxyConfigServiceTor::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void ProxyConfigServiceTor::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

ProxyConfigServiceTor::ConfigAvailability
ProxyConfigServiceTor::GetLatestProxyConfig(
    net::ProxyConfigWithAnnotation* config) {
  if (bypass_tor_proxy_config_for_testing_) {
    return CONFIG_UNSET;
  }
  // Until Tor's SOCKS endpoint is known, report the config as pending rather
  // than unset. Proxy resolution treats an unset config as DIRECT, and a
  // pending one holds requests until UpdateProxyURI() supplies the proxy.
  if (!proxy_server_.is_valid()) {
    return CONFIG_PENDING;
  }

  ProxyConfig proxy_config;
  proxy_config.proxy_rules().bypass_rules.AddRulesToSubtractImplicit();
  // Set the rules directly instead of round-tripping |proxy_server_| through
  // ProxyServerToProxyUri() and ProxyRules::ParseFromString(). After
  // SetNewTorCircuit() the SOCKS username is a site host, which can contain
  // proxy-rules separators (',', ';', '=') and would change the parsed rules.
  proxy_config.proxy_rules().type = ProxyConfig::ProxyRules::Type::PROXY_LIST;
  proxy_config.proxy_rules().single_proxies.SetSingleProxyServer(proxy_server_);
  *config =
      net::ProxyConfigWithAnnotation(proxy_config, kTorProxyTrafficAnnotation);

  return CONFIG_VALID;
}

// static
void ProxyConfigServiceTor::SetBypassTorProxyConfigForTesting(bool bypass) {
  bypass_tor_proxy_config_for_testing_ = bypass;
}

// static
NetworkTrafficAnnotationTag
ProxyConfigServiceTor::GetTorAnnotationTagForTesting() {
  return kTorProxyTrafficAnnotation;
}

TorProxyMap::TorProxyMap() = default;
TorProxyMap::~TorProxyMap() {
  timer_.Stop();
}

// static
std::string TorProxyMap::GenerateNewPassword() {
  std::vector<uint8_t> password(kTorPasswordLength);
  crypto::RandBytes(password);
  return base::HexEncode(password);
}

std::string TorProxyMap::Get(const std::string& username) {
  // Clear any expired entries, in case this one has expired.
  ClearExpiredEntries();

  // Check for an entry for this username.
  if (const auto* found = base::FindOrNull(map_, username)) {
    return found->first;
  }

  // No entry yet.  Check our watch and create one.
  const base::Time now = base::Time::Now();
  const std::string password = GenerateNewPassword();
  map_.emplace(username, std::make_pair(password, now));
  queue_.emplace(now, username);

  // Reschedule the timer for ten minutes from now so that this entry
  // won't last more than about ten minutes even if the user stops
  // using Tor for a while.
  // TODO(bridiver) - the timer should be in the ProxyConfigServiceTor class
  timer_.Stop();
  timer_.Start(FROM_HERE, kTenMins, this, &TorProxyMap::ClearExpiredEntries);

  return password;
}

size_t TorProxyMap::size() const {
  return map_.size();
}

void TorProxyMap::Erase(const std::string& username) {
  // Just erase it from the map.  There will remain an entry in the
  // queue, but it is harmless.  If anyone creates a new entry in the
  // map, the old entry in the queue will cease to affect it because
  // the timestamps won't match, and they will simultaneously create a
  // new entry in the queue.
  map_.erase(username);
}

void TorProxyMap::MaybeExpire(const std::string& username,
                              const base::Time& timestamp) {
  if (const auto* found = base::FindOrNull(map_, username)) {
    if (timestamp >= found->second) {
      Erase(username);
    }
  }
}

void TorProxyMap::ClearExpiredEntries() {
  const base::Time cutoff = base::Time::Now() - kTenMins;
  for (; !queue_.empty(); queue_.pop()) {
    // Check the timestamp.  If it's not older than the cutoff, stop.
    const std::pair<base::Time, std::string>* entry = &queue_.top();
    const base::Time timestamp = entry->first;
    if (!(timestamp < cutoff))
      break;

    // Remove the corresponding entry in the map if there is one and
    // if its timestamp is not newer.
    const std::string& username = entry->second;
    if (const auto* found = base::FindOrNull(map_, username)) {
      // If the timestamp on the map entry is the same as the
      // timestamp on the queue entry, then delete the map entry.
      // Otherwise, we assume the map entry was created by an explicit
      // request for a new identity, which will have its own entry in
      // the queue in order to last the full ten minutes.
      const base::Time map_timestamp = found->second;
      if (map_timestamp == timestamp) {
        map_.erase(username);
      }
    }
  }
}

}  // namespace net
