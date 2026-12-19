/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/net/proxy_resolution/proxy_config_service_tor.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "base/location.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "net/base/host_port_pair.h"
#include "net/base/network_anonymization_key.h"
#include "net/base/proxy_server.h"
#include "net/base/schemeful_site.h"
#include "net/dns/mock_host_resolver.h"
#include "net/proxy_resolution/configured_proxy_resolution_service.h"
#include "net/proxy_resolution/mock_proxy_resolver.h"
#include "net/proxy_resolution/proxy_config_service.h"
#include "net/proxy_resolution/proxy_config_with_annotation.h"
#include "net/proxy_resolution/proxy_info.h"
#include "net/test/test_with_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace {

// Site hosts that contain characters which the proxy-rules string grammar
// treats as separators. GURL keeps ',', ';' and '=' in special-URL hosts, and
// SchemefulSite keeps them in the site (an unknown last label is treated as
// the registry).
struct SeparatorSiteCase {
  std::string_view url;
  std::string_view key;
};

constexpr SeparatorSiteCase kSeparatorSiteCases[] = {
    {"http://example.com,x/", "example.com,x"},
    {"https://www.example.com,x/", "example.com,x"},
    {"http://a,b.com/", "a,b.com"},
    {"http://example.com;x/", "example.com;x"},
    {"http://a=b.x/", "a=b.x"},
    {"http://q=z.com;x/", "q=z.com;x"},
};

}  // namespace

namespace net {

class ProxyConfigServiceTorTest : public TestWithTaskEnvironment {
 public:
  ProxyConfigServiceTorTest()
      : TestWithTaskEnvironment(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME),
        proxy_uri_("socks5://127.0.0.1:5566") {}
  ProxyConfigServiceTorTest(const ProxyConfigServiceTorTest&) = delete;
  ProxyConfigServiceTorTest& operator=(const ProxyConfigServiceTorTest&) =
      delete;
  ~ProxyConfigServiceTorTest() override = default;

  void SetUp() override {
    auto config_service =
        net::ProxyConfigService::CreateSystemProxyConfigService(
            base::SingleThreadTaskRunner::GetCurrentDefault());

    service_ = std::make_unique<ConfiguredProxyResolutionService>(
        std::move(config_service),
        std::make_unique<MockAsyncProxyResolverFactory>(false),
        mock_host_resolver_.get(), nullptr,
        /*quick_check_enabled=*/true);
  }

  ConfiguredProxyResolutionService* service() { return service_.get(); }

  void CheckProxyServer(const base::Location& location,
                        const net::ProxyServer& proxy_server,
                        const std::string& expected_username) {
    SCOPED_TRACE(testing::Message() << location.ToString());
    ASSERT_TRUE(proxy_server.scheme() == ProxyServer::SCHEME_SOCKS5);
    ASSERT_EQ(proxy_server.host_port_pair().host(), "127.0.0.1");
    ASSERT_EQ(proxy_server.host_port_pair().port(), 5566);
    EXPECT_EQ(proxy_server.host_port_pair().username(), expected_username);
    EXPECT_TRUE(!proxy_server.host_port_pair().password().empty());
  }

  std::string proxy_uri() const { return proxy_uri_; }

 private:
  std::unique_ptr<MockHostResolverBase> mock_host_resolver_{nullptr};
  std::string proxy_uri_;
  std::unique_ptr<net::ConfiguredProxyResolutionService> service_;
};

TEST_F(ProxyConfigServiceTorTest, CircuitAnonymizationKey) {
  const struct {
    GURL url;
    std::string key;
  } cases[] = {
      {
          GURL("https://1.1.1.1/"),
          "1.1.1.1",
      },
      {
          GURL("https://1.1.1.1:53/"),
          "1.1.1.1",
      },
      {
          GURL("https://127.0.0.1/"),
          "127.0.0.1",
      },
      {
          GURL("https://127.0.0.53/"),
          "127.0.0.53",
      },
      {
          GURL("https://8.8.8.8/"),
          "8.8.8.8",
      },
      {
          GURL("https://8.8.8.8:80/"),
          "8.8.8.8",
      },
      {
          GURL("https://[::1]/"),
          "[::1]",
      },
      {
          GURL("https://check.torproject.org/"),
          "torproject.org",
      },
      {
          GURL("https://check.torproject.org/x"),
          "torproject.org",
      },
      {
          GURL("https://check.torproject.org/x?y"),
          "torproject.org",
      },
      {
          GURL("https://check.torproject.org/x?y#z"),
          "torproject.org",
      },
      {
          GURL("https://localhost/"),
          "localhost",
      },
      {
          GURL("https://localhost:8888/"),
          "localhost",
      },
      {
          GURL("https://user:pass@localhost:8888/"),
          "localhost",
      },
      {
          GURL("https://www.bbc.co.uk/"),
          "bbc.co.uk",
      },
  };

  for (auto& c : cases) {
    const GURL& url = c.url;
    const std::string& expected_key = c.key;
    std::string actual_key =
        ProxyConfigServiceTor::CircuitAnonymizationKey(url);

    EXPECT_EQ(expected_key, actual_key);
  }
}

TEST_F(ProxyConfigServiceTorTest, PendingUntilProxyURIIsKnown) {
  ProxyConfigServiceTor proxy_config_service;
  ProxyConfigWithAnnotation config;
  EXPECT_EQ(proxy_config_service.GetLatestProxyConfig(&config),
            ProxyConfigService::CONFIG_PENDING);

  proxy_config_service.UpdateProxyURI(proxy_uri());
  ASSERT_EQ(proxy_config_service.GetLatestProxyConfig(&config),
            ProxyConfigService::CONFIG_VALID);
  const ProxyServer proxy_server =
      config.value().proxy_rules().single_proxies.First().GetProxyServer(
          /*chain_index=*/0);
  EXPECT_EQ(proxy_server.scheme(), ProxyServer::SCHEME_SOCKS5);
  EXPECT_EQ(proxy_server.host_port_pair().host(), "127.0.0.1");
  EXPECT_EQ(proxy_server.host_port_pair().port(), 5566);
}

TEST_F(ProxyConfigServiceTorTest, SetNewTorCircuit) {
  const GURL site_url("https://check.torproject.org/");
  const std::string circuit_anonymization_key =
      ProxyConfigServiceTor::CircuitAnonymizationKey(site_url);

  ProxyConfigServiceTor proxy_config_service(proxy_uri());
  ProxyConfigWithAnnotation config;

  proxy_config_service.SetNewTorCircuit(site_url);
  proxy_config_service.GetLatestProxyConfig(&config);
  auto single_proxy =
      config.value().proxy_rules().single_proxies.First().GetProxyServer(
          /*chain_index=*/0);
  CheckProxyServer(FROM_HERE, single_proxy, circuit_anonymization_key);
}

TEST_F(ProxyConfigServiceTorTest, SetProxyAuthorization) {
  const GURL site_url("https://check.torproject.org/");
  const GURL site_url2("https://brave.com/");
  const std::string circuit_anonymization_key =
      ProxyConfigServiceTor::CircuitAnonymizationKey(site_url);
  const std::string circuit_anonymization_key2 =
      ProxyConfigServiceTor::CircuitAnonymizationKey(site_url2);
  const net::SchemefulSite site(site_url);
  const net::SchemefulSite site2(site_url2);
  const auto network_anonymization_key =
      net::NetworkAnonymizationKey::CreateFromFrameSite(site, site);
  const auto network_anonymization_key2 =
      net::NetworkAnonymizationKey::CreateFromFrameSite(site2, site2);

  ProxyConfigServiceTor proxy_config_service(proxy_uri());
  ProxyConfigWithAnnotation config;
  proxy_config_service.GetLatestProxyConfig(&config);

  ProxyInfo info;
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url, network_anonymization_key, service(), &info);
  auto proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key);

  // everything should still be the same on subsequent calls
  std::string password = proxy_server.host_port_pair().password();
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url, network_anonymization_key, service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key);

  // Test new tor circuit.
  proxy_config_service.SetNewTorCircuit(site_url);
  proxy_config_service.GetLatestProxyConfig(&config);
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url, network_anonymization_key, service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key);

  EXPECT_NE(proxy_server.host_port_pair().password(), password);

  // everything should still be the same on subsequent calls
  password = proxy_server.host_port_pair().password();
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url, network_anonymization_key, service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key);

  // SetNewTorCircuit should not affect other urls
  proxy_config_service.GetLatestProxyConfig(&config);
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url2, network_anonymization_key2, service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key2);
  EXPECT_NE(proxy_server.host_port_pair().password(), password);

  const auto tag = ProxyConfigServiceTor::GetTorAnnotationTagForTesting();
  // Empty config
  const ProxyConfigWithAnnotation empty_config(ProxyConfig(), tag);
  info = ProxyInfo();
  ProxyConfigServiceTor::SetProxyAuthorization(
      empty_config, site_url, network_anonymization_key, service(), &info);
  EXPECT_TRUE(info.is_empty());

  // Empty proxy rules
  const ProxyConfigWithAnnotation empty_proxy_rules_config(
      ProxyConfig::CreateForTesting(ProxyList()), tag);
  info = ProxyInfo();
  ProxyConfigServiceTor::SetProxyAuthorization(
      empty_proxy_rules_config, site_url, network_anonymization_key, service(),
      &info);
  EXPECT_TRUE(info.is_empty());
}

// A page sandboxed via `Content-Security-Policy: sandbox` has an opaque top
// frame site. Its requests must use the circuit of the site it came from, not
// one shared with other sandboxed sites.
TEST_F(ProxyConfigServiceTorTest, SetProxyAuthorizationOpaqueWithPrecursor) {
  const GURL site_url("https://www.example.com/");
  const GURL site_url2("https://brave.com/");
  const net::SchemefulSite opaque_site(
      url::Origin::Create(site_url).DeriveNewOpaqueOrigin());
  const net::SchemefulSite opaque_site2(
      url::Origin::Create(site_url2).DeriveNewOpaqueOrigin());
  ASSERT_TRUE(opaque_site.opaque());
  ASSERT_TRUE(opaque_site2.opaque());

  ProxyConfigServiceTor proxy_config_service(proxy_uri());
  ProxyConfigWithAnnotation config;
  proxy_config_service.GetLatestProxyConfig(&config);

  ProxyInfo info;
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url,
      net::NetworkAnonymizationKey::CreateFromFrameSite(opaque_site,
                                                        opaque_site),
      service(), &info);
  CheckProxyServer(FROM_HERE,
                   info.proxy_chain().GetProxyServer(/*server_index=*/0),
                   ProxyConfigServiceTor::CircuitAnonymizationKey(site_url));

  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url2,
      net::NetworkAnonymizationKey::CreateFromFrameSite(opaque_site2,
                                                        opaque_site2),
      service(), &info);
  CheckProxyServer(FROM_HERE,
                   info.proxy_chain().GetProxyServer(/*server_index=*/0),
                   ProxyConfigServiceTor::CircuitAnonymizationKey(site_url2));
}

// An opaque top frame site with no precursor must still get credentials of its
// own, and never the ones left in the config by SetNewTorCircuit().
TEST_F(ProxyConfigServiceTorTest, SetProxyAuthorizationOpaqueNoPrecursor) {
  const GURL site_url("https://check.torproject.org/");
  const net::SchemefulSite opaque_site{url::Origin()};
  const net::SchemefulSite opaque_site2{url::Origin()};
  ASSERT_TRUE(opaque_site.opaque());
  const auto key = net::NetworkAnonymizationKey::CreateFromFrameSite(
      opaque_site, opaque_site);
  const auto key2 = net::NetworkAnonymizationKey::CreateFromFrameSite(
      opaque_site2, opaque_site2);

  ProxyConfigServiceTor proxy_config_service(proxy_uri());
  proxy_config_service.SetNewTorCircuit(site_url);
  ProxyConfigWithAnnotation config;
  proxy_config_service.GetLatestProxyConfig(&config);
  const HostPortPair config_host_port = config.value()
                                            .proxy_rules()
                                            .single_proxies.First()
                                            .GetProxyServer(/*chain_index=*/0)
                                            .host_port_pair();

  ProxyInfo info;
  ProxyConfigServiceTor::SetProxyAuthorization(config, GURL(), key, service(),
                                               &info);
  const HostPortPair host_port =
      info.proxy_chain().GetProxyServer(/*server_index=*/0).host_port_pair();
  EXPECT_FALSE(host_port.username().empty());
  EXPECT_FALSE(host_port.password().empty());
  EXPECT_NE(host_port.username(), config_host_port.username());
  EXPECT_NE(host_port.password(), config_host_port.password());

  // The same opaque site keeps the same credentials.
  ProxyConfigServiceTor::SetProxyAuthorization(config, GURL(), key, service(),
                                               &info);
  const HostPortPair host_port_again =
      info.proxy_chain().GetProxyServer(/*server_index=*/0).host_port_pair();
  EXPECT_EQ(host_port_again.username(), host_port.username());
  EXPECT_EQ(host_port_again.password(), host_port.password());

  // A different opaque site gets different credentials.
  ProxyConfigServiceTor::SetProxyAuthorization(config, GURL(), key2, service(),
                                               &info);
  const HostPortPair host_port2 =
      info.proxy_chain().GetProxyServer(/*server_index=*/0).host_port_pair();
  EXPECT_NE(host_port2.username(), host_port.username());
  EXPECT_NE(host_port2.password(), host_port.password());
}

TEST_F(ProxyConfigServiceTorTest, ClearProxyAuthorization) {
  const GURL site_url("https://check.torproject.org/");
  const std::string circuit_anonymization_key =
      ProxyConfigServiceTor::CircuitAnonymizationKey(site_url);
  const net::SchemefulSite site(site_url);
  const auto network_anonymization_key =
      net::NetworkAnonymizationKey::CreateFromFrameSite(site, site);

  ProxyConfigServiceTor proxy_config_service(proxy_uri());
  ProxyConfigWithAnnotation config;
  proxy_config_service.GetLatestProxyConfig(&config);

  ProxyInfo info;
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url, network_anonymization_key, service(), &info);
  auto proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key);
  const std::string password = proxy_server.host_port_pair().password();

  // The same service keeps the site's credentials.
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url, network_anonymization_key, service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  EXPECT_EQ(proxy_server.host_port_pair().password(), password);

  // Once cleared, the service gets new credentials for the site.
  ProxyConfigServiceTor::ClearProxyAuthorization(service());
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url, network_anonymization_key, service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key);
  EXPECT_NE(proxy_server.host_port_pair().password(), password);
}

TEST_F(ProxyConfigServiceTorTest, SetProxyAuthorization_Subresources) {
  const GURL site_url1("https://brave.com/");
  const GURL site_url2("https://bravesoftware.com/");  // subresource
  const GURL site_url3("https://brave.software.com/");
  const net::SchemefulSite site1(site_url1);
  const net::SchemefulSite site2(site_url2);
  const net::SchemefulSite site3(site_url3);
  const auto network_anonymization_key_1_2 =
      net::NetworkAnonymizationKey::CreateFromFrameSite(site1, site2);
  const std::string circuit_anonymization_key1 =
      ProxyConfigServiceTor::CircuitAnonymizationKey(site_url1);
  const auto network_anonymization_key_3_2 =
      net::NetworkAnonymizationKey::CreateFromFrameSite(site3, site2);
  const std::string circuit_anonymization_key3 =
      ProxyConfigServiceTor::CircuitAnonymizationKey(site_url3);

  ProxyConfigServiceTor proxy_config_service(proxy_uri());
  ProxyConfigWithAnnotation config;
  proxy_config_service.GetLatestProxyConfig(&config);

  ProxyInfo info;
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url2, network_anonymization_key_1_2, service(), &info);
  auto proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key1);
  const auto password1 = proxy_server.host_port_pair().password();

  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url2, network_anonymization_key_3_2, service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key3);
  const auto password3 = proxy_server.host_port_pair().password();

  EXPECT_NE(password1, password3);
}

TEST_F(ProxyConfigServiceTorTest, CircuitTimeout) {
  const GURL site_url("https://brave.com/");
  const std::string circuit_anonymization_key =
      ProxyConfigServiceTor::CircuitAnonymizationKey(site_url);
  const net::SchemefulSite site(site_url);
  const auto network_anonymization_key =
      net::NetworkAnonymizationKey::CreateFromFrameSite(site, site);

  ProxyConfigServiceTor proxy_config_service(proxy_uri());
  ProxyConfigWithAnnotation config;
  proxy_config_service.GetLatestProxyConfig(&config);

  ProxyInfo info;
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url, network_anonymization_key, service(), &info);
  auto proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key);

  auto password = proxy_server.host_port_pair().password();

  // password is still the same
  FastForwardBy(base::Minutes(9));
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url, network_anonymization_key, service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key);
  EXPECT_EQ(proxy_server.host_port_pair().password(), password);

  // Exceeds 10 mins, new password is generated
  FastForwardBy(base::Minutes(2));
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url, network_anonymization_key, service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key);
  EXPECT_NE(proxy_server.host_port_pair().password(), password);
  password = proxy_server.host_port_pair().password();

  // Another timeout
  FastForwardBy(base::Minutes(11));
  ProxyConfigServiceTor::SetProxyAuthorization(
      config, site_url, network_anonymization_key, service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(/*server_index=*/0);
  CheckProxyServer(FROM_HERE, proxy_server, circuit_anonymization_key);
  EXPECT_NE(proxy_server.host_port_pair().password(), password);
}

// Regression test: with a max-heap priority queue, ClearExpiredEntries()
// checks the newest entry first and breaks immediately if it's not expired,
// leaving older expired entries in the map. This test requires a min-heap.
TEST_F(ProxyConfigServiceTorTest, CircuitTimeout_MultiSite) {
  const GURL site_url1("https://brave.com/");
  const GURL site_url2("https://torproject.org/");
  const net::SchemefulSite site1(site_url1);
  const net::SchemefulSite site2(site_url2);
  const auto nak1 =
      net::NetworkAnonymizationKey::CreateFromFrameSite(site1, site1);
  const auto nak2 =
      net::NetworkAnonymizationKey::CreateFromFrameSite(site2, site2);

  ProxyConfigServiceTor proxy_config_service(proxy_uri());
  ProxyConfigWithAnnotation config;
  proxy_config_service.GetLatestProxyConfig(&config);

  // T=0: Visit site1, get initial password.
  ProxyInfo info;
  ProxyConfigServiceTor::SetProxyAuthorization(config, site_url1, nak1,
                                               service(), &info);
  auto proxy_server = info.proxy_chain().GetProxyServer(0);
  const std::string password1_initial =
      proxy_server.host_port_pair().password();

  // T=5min: Visit site2 (creates a newer queue entry).
  FastForwardBy(base::Minutes(5));
  ProxyConfigServiceTor::SetProxyAuthorization(config, site_url2, nak2,
                                               service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(0);
  const std::string password2_initial =
      proxy_server.host_port_pair().password();

  // T=11min: site1's credential is 11 minutes old (> 10min cutoff),
  // should be expired. site2's credential is 6 minutes old, should
  // still be valid.
  FastForwardBy(base::Minutes(6));
  ProxyConfigServiceTor::SetProxyAuthorization(config, site_url1, nak1,
                                               service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(0);
  EXPECT_NE(password1_initial, proxy_server.host_port_pair().password())
      << "site1 credential should have expired after 11 minutes";

  ProxyConfigServiceTor::SetProxyAuthorization(config, site_url2, nak2,
                                               service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(0);
  EXPECT_EQ(password2_initial, proxy_server.host_port_pair().password())
      << "site2 credential should still be valid at 6 minutes";

  // T=16min: Now site2's credential is also 11 minutes old, should expire.
  FastForwardBy(base::Minutes(5));
  ProxyConfigServiceTor::SetProxyAuthorization(config, site_url2, nak2,
                                               service(), &info);
  proxy_server = info.proxy_chain().GetProxyServer(0);
  EXPECT_NE(password2_initial, proxy_server.host_port_pair().password())
      << "site2 credential should have expired after 11 minutes";
}

TEST_F(ProxyConfigServiceTorTest, SetProxyAuthorization_SeparatorCharsInSite) {
  ProxyConfigServiceTor proxy_config_service(proxy_uri());
  ProxyConfigWithAnnotation config;
  proxy_config_service.GetLatestProxyConfig(&config);

  for (const auto& c : kSeparatorSiteCases) {
    SCOPED_TRACE(c.url);
    const GURL url(c.url);
    ASSERT_TRUE(url.is_valid());
    std::string expected_key{c.key};
    const std::string circuit_anonymization_key =
        ProxyConfigServiceTor::CircuitAnonymizationKey(url);
    EXPECT_EQ(circuit_anonymization_key, expected_key);

    const net::SchemefulSite site(url);
    const auto network_anonymization_key =
        net::NetworkAnonymizationKey::CreateFromFrameSite(site, site);

    ProxyInfo info;
    ProxyConfigServiceTor::SetProxyAuthorization(
        config, url, network_anonymization_key, service(), &info);
    ASSERT_FALSE(info.is_empty());
    ASSERT_FALSE(info.is_direct());
    ASSERT_EQ(info.proxy_list().size(), 1u);
    ASSERT_TRUE(info.proxy_chain().is_single_proxy());
    CheckProxyServer(FROM_HERE,
                     info.proxy_chain().GetProxyServer(/*server_index=*/0),
                     circuit_anonymization_key);
    EXPECT_EQ(info.traffic_annotation().unique_id_hash_code,
              ProxyConfigServiceTor::GetTorAnnotationTagForTesting()
                  .unique_id_hash_code);
  }
}

TEST_F(ProxyConfigServiceTorTest, SetNewTorCircuit_SeparatorCharsInSite) {
  const GURL other_url("https://brave.com/");
  const net::SchemefulSite other_site(other_url);
  const auto other_network_anonymization_key =
      net::NetworkAnonymizationKey::CreateFromFrameSite(other_site, other_site);

  for (const auto& c : kSeparatorSiteCases) {
    SCOPED_TRACE(c.url);
    const GURL url(c.url);
    const std::string expected_key{c.key};
    ProxyConfigServiceTor proxy_config_service(proxy_uri());
    proxy_config_service.SetNewTorCircuit(url);

    ProxyConfigWithAnnotation config;
    ASSERT_EQ(proxy_config_service.GetLatestProxyConfig(&config),
              ProxyConfigService::CONFIG_VALID);
    const auto& rules = config.value().proxy_rules();
    ASSERT_EQ(rules.type, ProxyConfig::ProxyRules::Type::PROXY_LIST);
    ASSERT_EQ(rules.single_proxies.size(), 1u);
    ASSERT_TRUE(rules.single_proxies.First().is_single_proxy());
    CheckProxyServer(
        FROM_HERE,
        rules.single_proxies.First().GetProxyServer(/*chain_index=*/0),
        expected_key);

    // Rules without per-request credentials still select the Tor endpoint.
    ProxyInfo applied;
    rules.Apply(url, &applied);
    ASSERT_FALSE(applied.is_direct());
    ASSERT_EQ(applied.proxy_list().size(), 1u);
    CheckProxyServer(FROM_HERE,
                     applied.proxy_chain().GetProxyServer(/*server_index=*/0),
                     expected_key);

    // Per-request credentials for another site are built on the same endpoint.
    ProxyInfo info;
    ProxyConfigServiceTor::SetProxyAuthorization(
        config, other_url, other_network_anonymization_key, service(), &info);
    ASSERT_FALSE(info.is_direct());
    ASSERT_EQ(info.proxy_list().size(), 1u);
    CheckProxyServer(FROM_HERE,
                     info.proxy_chain().GetProxyServer(/*server_index=*/0),
                     ProxyConfigServiceTor::CircuitAnonymizationKey(other_url));
    EXPECT_EQ(info.traffic_annotation().unique_id_hash_code,
              ProxyConfigServiceTor::GetTorAnnotationTagForTesting()
                  .unique_id_hash_code);
  }
}

}  // namespace net
