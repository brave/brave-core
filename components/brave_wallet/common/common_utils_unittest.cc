/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/common/common_utils.h"

#include <stddef.h>

#include <vector>

#include "base/test/gtest_util.h"
#include "base/test/scoped_feature_list.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/test_utils.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/origin.h"

using testing::ElementsAreArray;

namespace brave_wallet {

TEST(CommonUtils, IsEthereumKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kDefault) {
      EXPECT_TRUE(IsEthereumKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsEthereumKeyring(keyring_id));
    }
  }
}
TEST(CommonUtils, IsEthereumAccount) {
  EXPECT_FALSE(IsEthereumAccount(nullptr));

  EXPECT_FALSE(IsEthereumAccount(MakeIndexBasedAccountId(
      mojom::CoinType::BTC, mojom::KeyringId::kBitcoin84,
      mojom::AccountKind::kDerived, 4)));
  EXPECT_TRUE(IsEthereumAccount(
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived, "addr")));
  EXPECT_TRUE(IsEthereumAccount(
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kImported, "addr")));
}

TEST(CommonUtils, IsSolanaKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kSolana) {
      EXPECT_TRUE(IsSolanaKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsSolanaKeyring(keyring_id));
    }
  }
}
TEST(CommonUtils, IsSolanaAccount) {
  EXPECT_FALSE(IsSolanaAccount(nullptr));

  EXPECT_FALSE(IsSolanaAccount(MakeIndexBasedAccountId(
      mojom::CoinType::BTC, mojom::KeyringId::kBitcoin84,
      mojom::AccountKind::kDerived, 4)));
  EXPECT_TRUE(IsSolanaAccount(
      MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                    mojom::AccountKind::kDerived, "addr")));
  EXPECT_TRUE(IsSolanaAccount(
      MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                    mojom::AccountKind::kImported, "addr")));
}

TEST(CommonUtils, IsFilecoinKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kFilecoin ||
        keyring_id == mojom::KeyringId::kFilecoinTestnet) {
      EXPECT_TRUE(IsFilecoinKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsFilecoinKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsFilecoinAccount) {
  EXPECT_FALSE(IsFilecoinAccount(nullptr));

  EXPECT_FALSE(IsFilecoinAccount(MakeIndexBasedAccountId(
      mojom::CoinType::BTC, mojom::KeyringId::kBitcoin84,
      mojom::AccountKind::kDerived, 4)));

  EXPECT_TRUE(IsFilecoinAccount(
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
                    mojom::AccountKind::kDerived, "addr")));
  EXPECT_TRUE(IsFilecoinAccount(
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoinTestnet,
                    mojom::AccountKind::kDerived, "addr")));
  EXPECT_TRUE(IsFilecoinAccount(
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
                    mojom::AccountKind::kImported, "addr")));
  EXPECT_TRUE(IsFilecoinAccount(
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoinTestnet,
                    mojom::AccountKind::kDerived, "addr")));
  EXPECT_TRUE(IsFilecoinAccount(
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoinTestnet,
                    mojom::AccountKind::kImported, "addr")));
}

TEST(CommonUtils, IsBitcoinKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kBitcoin84 ||
        keyring_id == mojom::KeyringId::kBitcoin84Testnet ||
        keyring_id == mojom::KeyringId::kBitcoinImport ||
        keyring_id == mojom::KeyringId::kBitcoinImportTestnet ||
        keyring_id == mojom::KeyringId::kBitcoinHardware ||
        keyring_id == mojom::KeyringId::kBitcoinHardwareTestnet) {
      EXPECT_TRUE(IsBitcoinKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsBitcoinKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsBitcoinHDKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kBitcoin84 ||
        keyring_id == mojom::KeyringId::kBitcoin84Testnet) {
      EXPECT_TRUE(IsBitcoinHDKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsBitcoinHDKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsBitcoinImportKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kBitcoinImport ||
        keyring_id == mojom::KeyringId::kBitcoinImportTestnet) {
      EXPECT_TRUE(IsBitcoinImportKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsBitcoinImportKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsBitcoinHardwareKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kBitcoinHardware ||
        keyring_id == mojom::KeyringId::kBitcoinHardwareTestnet) {
      EXPECT_TRUE(IsBitcoinHardwareKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsBitcoinHardwareKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsBitcoinMainnetKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kBitcoin84 ||
        keyring_id == mojom::KeyringId::kBitcoinImport ||
        keyring_id == mojom::KeyringId::kBitcoinHardware) {
      EXPECT_TRUE(IsBitcoinMainnetKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsBitcoinMainnetKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsBitcoinTestnetKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kBitcoin84Testnet ||
        keyring_id == mojom::KeyringId::kBitcoinImportTestnet ||
        keyring_id == mojom::KeyringId::kBitcoinHardwareTestnet) {
      EXPECT_TRUE(IsBitcoinTestnetKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsBitcoinTestnetKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsBitcoinNetwork) {
  EXPECT_TRUE(IsBitcoinNetwork(mojom::kBitcoinMainnet));
  EXPECT_TRUE(IsBitcoinNetwork(mojom::kBitcoinTestnet));

  EXPECT_FALSE(IsBitcoinNetwork(mojom::kMainnetChainId));
  EXPECT_FALSE(IsBitcoinNetwork(mojom::kFilecoinMainnet));
  EXPECT_FALSE(IsBitcoinNetwork(mojom::kSolanaMainnet));
  EXPECT_FALSE(IsBitcoinNetwork(""));
  EXPECT_FALSE(IsBitcoinNetwork("abc"));
}

TEST(CommonUtils, IsBitcoinAccount) {
  EXPECT_FALSE(IsBitcoinAccount(nullptr));

  EXPECT_TRUE(IsBitcoinAccount(MakeIndexBasedAccountId(
      mojom::CoinType::BTC, mojom::KeyringId::kBitcoin84,
      mojom::AccountKind::kDerived, 4)));
  EXPECT_TRUE(IsBitcoinAccount(MakeIndexBasedAccountId(
      mojom::CoinType::BTC, mojom::KeyringId::kBitcoin84Testnet,
      mojom::AccountKind::kDerived, 7)));

  EXPECT_FALSE(IsBitcoinAccount(
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived, "0xasdf")));
  EXPECT_FALSE(IsBitcoinAccount(
      MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                    mojom::AccountKind::kDerived, "0xasdf")));
  EXPECT_FALSE(IsBitcoinAccount(
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
                    mojom::AccountKind::kImported, "0xasdf")));
}

TEST(CommonUtils, IsZCashKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kZCashMainnet ||
        keyring_id == mojom::KeyringId::kZCashTestnet ||
        keyring_id == mojom::KeyringId::kZCashHardware ||
        keyring_id == mojom::KeyringId::kZCashHardwareTestnet) {
      EXPECT_TRUE(IsZCashKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsZCashKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsZCashMainnetKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kZCashMainnet ||
        keyring_id == mojom::KeyringId::kZCashHardware) {
      EXPECT_TRUE(IsZCashMainnetKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsZCashMainnetKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsZCashTestnetKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kZCashTestnet ||
        keyring_id == mojom::KeyringId::kZCashHardwareTestnet) {
      EXPECT_TRUE(IsZCashTestnetKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsZCashTestnetKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsZCashNetwork) {
  EXPECT_TRUE(IsZCashNetwork(mojom::kZCashMainnet));
  EXPECT_TRUE(IsZCashNetwork(mojom::kZCashTestnet));

  EXPECT_FALSE(IsZCashNetwork(mojom::kMainnetChainId));
  EXPECT_FALSE(IsZCashNetwork(mojom::kFilecoinMainnet));
  EXPECT_FALSE(IsZCashNetwork(mojom::kSolanaMainnet));
  EXPECT_FALSE(IsZCashNetwork(""));
  EXPECT_FALSE(IsZCashNetwork("abc"));
}

TEST(CommonUtils, IsZCashAccount) {
  EXPECT_FALSE(IsZCashAccount(nullptr));

  EXPECT_TRUE(IsZCashAccount(MakeIndexBasedAccountId(
      mojom::CoinType::ZEC, mojom::KeyringId::kZCashMainnet,
      mojom::AccountKind::kDerived, 4)));
  EXPECT_TRUE(IsZCashAccount(MakeIndexBasedAccountId(
      mojom::CoinType::ZEC, mojom::KeyringId::kZCashTestnet,
      mojom::AccountKind::kDerived, 7)));

  EXPECT_FALSE(IsZCashAccount(
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived, "0xasdf")));
  EXPECT_FALSE(IsZCashAccount(
      MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                    mojom::AccountKind::kDerived, "0xasdf")));
  EXPECT_FALSE(IsZCashAccount(
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
                    mojom::AccountKind::kImported, "0xasdf")));
}

TEST(CommonUtils, IsCardanoKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kCardanoMainnet ||
        keyring_id == mojom::KeyringId::kCardanoTestnet) {
      EXPECT_TRUE(IsCardanoKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsCardanoKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsCardanoHDKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kCardanoMainnet ||
        keyring_id == mojom::KeyringId::kCardanoTestnet) {
      EXPECT_TRUE(IsCardanoHDKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsCardanoHDKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsCardanoImportKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    EXPECT_FALSE(IsCardanoImportKeyring(keyring_id));
  }
}

TEST(CommonUtils, IsCardanoHardwareKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    EXPECT_FALSE(IsCardanoHardwareKeyring(keyring_id));
  }
}

TEST(CommonUtils, IsCardanoMainnetKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kCardanoMainnet) {
      EXPECT_TRUE(IsCardanoMainnetKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsCardanoMainnetKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsCardanoTestnetKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kCardanoTestnet) {
      EXPECT_TRUE(IsCardanoTestnetKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsCardanoTestnetKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsCardanoNetwork) {
  EXPECT_TRUE(IsCardanoNetwork(mojom::kCardanoMainnet));
  EXPECT_TRUE(IsCardanoNetwork(mojom::kCardanoTestnet));

  EXPECT_FALSE(IsCardanoNetwork(mojom::kMainnetChainId));
  EXPECT_FALSE(IsCardanoNetwork(mojom::kFilecoinMainnet));
  EXPECT_FALSE(IsCardanoNetwork(mojom::kSolanaMainnet));
  EXPECT_FALSE(IsCardanoNetwork(mojom::kBitcoinMainnet));
  EXPECT_FALSE(IsCardanoNetwork(""));
  EXPECT_FALSE(IsCardanoNetwork("abc"));
}

TEST(CommonUtils, IsCardanoAccount) {
  EXPECT_TRUE(IsCardanoAccount(MakeIndexBasedAccountId(
      mojom::CoinType::ADA, mojom::KeyringId::kCardanoMainnet,
      mojom::AccountKind::kDerived, 4)));
  EXPECT_TRUE(IsCardanoAccount(MakeIndexBasedAccountId(
      mojom::CoinType::ADA, mojom::KeyringId::kCardanoTestnet,
      mojom::AccountKind::kDerived, 7)));

  EXPECT_FALSE(IsCardanoAccount(
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived, "0xasdf")));
  EXPECT_FALSE(IsCardanoAccount(
      MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                    mojom::AccountKind::kDerived, "0xasdf")));
  EXPECT_FALSE(IsCardanoAccount(
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
                    mojom::AccountKind::kImported, "0xasdf")));
}

TEST(CommonUtils, GetNetworkForCardanoKeyring) {
  EXPECT_EQ(mojom::kCardanoMainnet,
            GetNetworkForCardanoKeyring(mojom::KeyringId::kCardanoMainnet));
  EXPECT_EQ(mojom::kCardanoTestnet,
            GetNetworkForCardanoKeyring(mojom::KeyringId::kCardanoTestnet));
}

TEST(CommonUtils, GetNetworkForCardanoAccount) {
  EXPECT_EQ(mojom::kCardanoMainnet,
            GetNetworkForCardanoAccount(MakeIndexBasedAccountId(
                mojom::CoinType::ADA, mojom::KeyringId::kCardanoMainnet,
                mojom::AccountKind::kDerived, 123)));
  EXPECT_EQ(mojom::kCardanoTestnet,
            GetNetworkForCardanoAccount(MakeIndexBasedAccountId(
                mojom::CoinType::ADA, mojom::KeyringId::kCardanoTestnet,
                mojom::AccountKind::kDerived, 123)));
}

TEST(CommonUtils, IsPolkadotKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kPolkadotMainnet ||
        keyring_id == mojom::KeyringId::kPolkadotTestnet ||
        keyring_id == mojom::KeyringId::kPolkadotImport ||
        keyring_id == mojom::KeyringId::kPolkadotImportTestnet) {
      EXPECT_TRUE(IsPolkadotKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsPolkadotKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsPolkadotImportKeyring) {
  for (const auto& keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kPolkadotImport ||
        keyring_id == mojom::KeyringId::kPolkadotImportTestnet) {
      EXPECT_TRUE(IsPolkadotImportKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsPolkadotImportKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, IsPolkadotRelayNetwork) {
  EXPECT_TRUE(IsPolkadotRelayNetwork(mojom::kPolkadotMainnet));
  EXPECT_TRUE(IsPolkadotRelayNetwork(mojom::kPolkadotTestnet));

  EXPECT_FALSE(IsPolkadotRelayNetwork(mojom::kMainnetChainId));
  EXPECT_FALSE(IsPolkadotRelayNetwork(mojom::kFilecoinMainnet));
  EXPECT_FALSE(IsPolkadotRelayNetwork(mojom::kSolanaMainnet));
  EXPECT_FALSE(IsPolkadotRelayNetwork(mojom::kBitcoinMainnet));
  EXPECT_FALSE(IsPolkadotRelayNetwork(""));
  EXPECT_FALSE(IsPolkadotRelayNetwork("abc"));
}

TEST(CommonUtils, GetActiveEndpointUrl) {
  mojom::NetworkInfo chain = GetTestNetworkInfo1();
  EXPECT_EQ(GURL("https://url1.com"), GetActiveEndpointUrl(chain));
  chain.active_rpc_endpoint_index = -1;
  EXPECT_EQ(GURL(), GetActiveEndpointUrl(chain));
  chain.active_rpc_endpoint_index = 1;
  EXPECT_EQ(GURL(), GetActiveEndpointUrl(chain));

  chain.active_rpc_endpoint_index = 2;
  chain.rpc_endpoints.emplace_back("https://brave.com");
  chain.rpc_endpoints.emplace_back("https://test.com");
  EXPECT_EQ(GURL("https://test.com"), GetActiveEndpointUrl(chain));

  chain.active_rpc_endpoint_index = 0;
  chain.rpc_endpoints.clear();
  EXPECT_EQ(GURL(), GetActiveEndpointUrl(chain));
}

TEST(CommonUtils, GetEnabledCoins) {
  base::test::ScopedFeatureList disabled_feature_list;
  const std::vector<base::test::FeatureRef> coin_features = {
      features::kBraveWalletBitcoinFeature, features::kBraveWalletZCashFeature,
      features::kBraveWalletCardanoFeature,
      features::kBraveWalletPolkadotFeature};
  disabled_feature_list.InitWithFeatures({}, coin_features);

  uint32_t test_cases_count = (1 << coin_features.size());
  for (uint32_t test_case = 0; test_case < test_cases_count; ++test_case) {
    std::vector<base::test::FeatureRef> enabled_features;
    for (uint32_t feature = 0; feature < coin_features.size(); ++feature) {
      if ((1 << feature) & test_case) {
        enabled_features.emplace_back(coin_features[feature]);
      }
    }

    base::test::ScopedFeatureList feature_list;
    feature_list.InitWithFeatures(enabled_features, {});

    auto coins = GetEnabledCoins();
    size_t last_pos = 0;

    EXPECT_EQ(coins[last_pos++], mojom::CoinType::ETH);
    EXPECT_EQ(coins[last_pos++], mojom::CoinType::SOL);
    EXPECT_EQ(coins[last_pos++], mojom::CoinType::FIL);

    if (IsBitcoinEnabled()) {
      EXPECT_EQ(coins[last_pos++], mojom::CoinType::BTC);
    }

    if (IsZCashEnabled()) {
      EXPECT_EQ(coins[last_pos++], mojom::CoinType::ZEC);
    }

    if (IsCardanoEnabled()) {
      EXPECT_EQ(coins[last_pos++], mojom::CoinType::ADA);
    }

    if (IsPolkadotEnabled()) {
      EXPECT_EQ(coins[last_pos++], mojom::CoinType::DOT);
    }

    EXPECT_EQ(last_pos, coins.size());
  }

  static_assert(AllCoinsTested<7>());
}

TEST(CommonUtils, GetEnabledKeyrings) {
  base::test::ScopedFeatureList disabled_feature_list;
  const std::vector<base::test::FeatureRef> coin_features = {
      features::kBraveWalletBitcoinFeature,
      features::kBraveWalletZCashFeature,
      features::kBraveWalletBitcoinImportFeature,
      features::kBraveWalletBitcoinLedgerFeature,
      features::kBraveWalletCardanoFeature,
      features::kBraveWalletPolkadotFeature,
  };
  disabled_feature_list.InitWithFeatures({}, coin_features);

  uint32_t test_cases_count = (1 << coin_features.size());
  for (uint32_t test_case = 0; test_case < test_cases_count; ++test_case) {
    std::vector<base::test::FeatureRef> enabled_features;
    for (uint32_t feature = 0; feature < coin_features.size(); ++feature) {
      if ((1 << feature) & test_case) {
        enabled_features.emplace_back(coin_features[feature]);
      }
    }

    base::test::ScopedFeatureList feature_list;
    feature_list.InitWithFeatures(enabled_features, {});

    auto keyrings = GetEnabledKeyrings();
    size_t last_pos = 0;

    EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kDefault);

    EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kFilecoin);
    EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kFilecoinTestnet);

    EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kSolana);

    if (IsBitcoinEnabled()) {
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kBitcoin84);
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kBitcoin84Testnet);
      if (IsBitcoinImportEnabled()) {
        EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kBitcoinImport);
        EXPECT_EQ(keyrings[last_pos++],
                  mojom::KeyringId::kBitcoinImportTestnet);
      }
      if (IsBitcoinLedgerEnabled()) {
        EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kBitcoinHardware);
        EXPECT_EQ(keyrings[last_pos++],
                  mojom::KeyringId::kBitcoinHardwareTestnet);
      }
    }

    if (IsZCashEnabled()) {
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kZCashMainnet);
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kZCashTestnet);
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kZCashHardware);
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kZCashHardwareTestnet);
    }

    if (IsCardanoEnabled()) {
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kCardanoMainnet);
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kCardanoTestnet);
    }

    if (IsPolkadotEnabled()) {
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kPolkadotMainnet);
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kPolkadotTestnet);
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kPolkadotImport);
      EXPECT_EQ(keyrings[last_pos++], mojom::KeyringId::kPolkadotImportTestnet);
    }

    EXPECT_EQ(last_pos, keyrings.size());
  }

  static_assert(AllKeyringsTested<20>());
}

TEST(CommonUtils, GetPolkadotKeyrings) {
  EXPECT_THAT(GetPolkadotKeyrings(),
              ElementsAreArray({mojom::KeyringId::kPolkadotMainnet,
                                mojom::KeyringId::kPolkadotTestnet,
                                mojom::KeyringId::kPolkadotImport,
                                mojom::KeyringId::kPolkadotImportTestnet}));
}

TEST(CommonUtils, GetSupportedKeyringsForKnownNetwork) {
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::ETH,
                                                  mojom::kMainnetChainId),
              ElementsAreArray({mojom::KeyringId::kDefault}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(
                  mojom::CoinType::ETH, mojom::kPolygonMainnetChainId),
              ElementsAreArray({mojom::KeyringId::kDefault}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::ETH,
                                                  "any chain id allowed"),
              ElementsAreArray({mojom::KeyringId::kDefault}));

  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::SOL,
                                                  mojom::kSolanaMainnet),
              ElementsAreArray({mojom::KeyringId::kSolana}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::SOL,
                                                  mojom::kSolanaTestnet),
              ElementsAreArray({mojom::KeyringId::kSolana}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::SOL,
                                                  "any chain id allowed"),
              ElementsAreArray({mojom::KeyringId::kSolana}));

  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::FIL,
                                                  mojom::kFilecoinMainnet),
              ElementsAreArray({mojom::KeyringId::kFilecoin}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::FIL,
                                                  mojom::kFilecoinTestnet),
              ElementsAreArray({mojom::KeyringId::kFilecoinTestnet}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::FIL,
                                                  "any non mainnet chain"),
              ElementsAreArray({mojom::KeyringId::kFilecoinTestnet}));

  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::BTC,
                                                  mojom::kBitcoinMainnet),
              ElementsAreArray({mojom::KeyringId::kBitcoin84,
                                mojom::KeyringId::kBitcoinImport,
                                mojom::KeyringId::kBitcoinHardware}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::BTC,
                                                  mojom::kBitcoinTestnet),
              ElementsAreArray({mojom::KeyringId::kBitcoin84Testnet,
                                mojom::KeyringId::kBitcoinImportTestnet,
                                mojom::KeyringId::kBitcoinHardwareTestnet}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::BTC,
                                                  "any non mainnet chain"),
              ElementsAreArray({mojom::KeyringId::kBitcoin84Testnet,
                                mojom::KeyringId::kBitcoinImportTestnet,
                                mojom::KeyringId::kBitcoinHardwareTestnet}));

  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::ZEC,
                                                  mojom::kZCashMainnet),
              ElementsAreArray({mojom::KeyringId::kZCashMainnet,
                                mojom::KeyringId::kZCashHardware}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::ZEC,
                                                  mojom::kZCashTestnet),
              ElementsAreArray({mojom::KeyringId::kZCashTestnet,
                                mojom::KeyringId::kZCashHardwareTestnet}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::ZEC,
                                                  "any non mainnet chain"),
              ElementsAreArray({mojom::KeyringId::kZCashTestnet,
                                mojom::KeyringId::kZCashHardwareTestnet}));

  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::ADA,
                                                  mojom::kCardanoMainnet),
              ElementsAreArray({mojom::KeyringId::kCardanoMainnet}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::ADA,
                                                  mojom::kCardanoTestnet),
              ElementsAreArray({mojom::KeyringId::kCardanoTestnet}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::ADA,
                                                  "any non mainnet chain"),
              ElementsAreArray({mojom::KeyringId::kCardanoTestnet}));

  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::DOT,
                                                  mojom::kPolkadotMainnet),
              ElementsAreArray({mojom::KeyringId::kPolkadotMainnet,
                                mojom::KeyringId::kPolkadotImport}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(
                  mojom::CoinType::DOT, mojom::kPolkadotMainnetAssetHub),
              ElementsAreArray({mojom::KeyringId::kPolkadotMainnet,
                                mojom::KeyringId::kPolkadotImport}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(mojom::CoinType::DOT,
                                                  mojom::kPolkadotTestnet),
              ElementsAreArray({mojom::KeyringId::kPolkadotTestnet,
                                mojom::KeyringId::kPolkadotImportTestnet}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(
                  mojom::CoinType::DOT, mojom::kPolkadotTestnetAssetHub),
              ElementsAreArray({mojom::KeyringId::kPolkadotTestnet,
                                mojom::KeyringId::kPolkadotImportTestnet}));
  EXPECT_THAT(GetSupportedKeyringsForKnownNetwork(
                  mojom::CoinType::DOT, mojom::kPolkadotPaseoAssetHub),
              ElementsAreArray({mojom::KeyringId::kPolkadotTestnet,
                                mojom::KeyringId::kPolkadotImportTestnet}));

  static_assert(AllCoinsTested<7>());

  static_assert(AllKeyringsTested<20>());
}

TEST(CommonUtilsDeathTest, MakeAccountId) {
  auto id = *MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                           mojom::AccountKind::kDerived,
                           "0xA0b86991c6218b36c1d19d4a2e9eb0ce3606eb48");
  EXPECT_EQ(id.coin, mojom::CoinType::ETH);
  EXPECT_EQ(id.keyring_id, mojom::KeyringId::kDefault);
  EXPECT_EQ(id.kind, mojom::AccountKind::kDerived);
  EXPECT_EQ(id.address, "0xA0b86991c6218b36c1d19d4a2e9eb0ce3606eb48");
  EXPECT_EQ(id.account_index, 0u);

  EXPECT_EQ(id.unique_key, "60_0_0_0xA0b86991c6218b36c1d19d4a2e9eb0ce3606eb48");

  // Same AccountId
  EXPECT_EQ(
      id.unique_key,
      MakeAccountId(id.coin, id.keyring_id, id.kind, id.address)->unique_key);

  // Coin differs
  for (const auto& coin : kAllCoins) {
    if (coin == mojom::CoinType::ETH) {
      continue;
    } else if (coin == mojom::CoinType::BTC || coin == mojom::CoinType::ZEC ||
               coin == mojom::CoinType::ADA || coin == mojom::CoinType::DOT) {
      EXPECT_DCHECK_DEATH(
          MakeAccountId(coin, id.keyring_id, id.kind, id.address));
    } else {
      EXPECT_NE(
          id.unique_key,
          MakeAccountId(coin, id.keyring_id, id.kind, id.address)->unique_key);
    }
  }

  // Keyring differs
  for (const auto& keyring : kAllKeyrings) {
    if (keyring == mojom::KeyringId::kDefault) {
      continue;
    } else if (!IsDeprecatedAddressBasedKeyring(keyring)) {
      EXPECT_DCHECK_DEATH(MakeAccountId(id.coin, keyring, id.kind, id.address));
    } else {
      EXPECT_NE(
          id.unique_key,
          MakeAccountId(id.coin, keyring, id.kind, id.address)->unique_key);
    }
  }

  // Kind differs
  EXPECT_NE(id.unique_key,
            MakeAccountId(id.coin, id.keyring_id, mojom::AccountKind::kImported,
                          id.address)
                ->unique_key);

  // Address differs
  EXPECT_NE(
      id.unique_key,
      MakeAccountId(id.coin, id.keyring_id, id.kind, "0x123")->unique_key);

  EXPECT_TRUE(MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                            mojom::AccountKind::kDerived, "0xabc"));
  EXPECT_TRUE(MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kDefault,
                            mojom::AccountKind::kDerived, "0xabc"));
  EXPECT_TRUE(MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kDefault,
                            mojom::AccountKind::kDerived, "0xabc"));
  EXPECT_DCHECK_DEATH(MakeAccountId(mojom::CoinType::BTC,
                                    mojom::KeyringId::kBitcoin84,
                                    mojom::AccountKind::kDerived, "0xabc"));
  EXPECT_DCHECK_DEATH(MakeAccountId(mojom::CoinType::ZEC,
                                    mojom::KeyringId::kZCashMainnet,
                                    mojom::AccountKind::kDerived, "0xabc"));
  EXPECT_DCHECK_DEATH(MakeAccountId(mojom::CoinType::ADA,
                                    mojom::KeyringId::kCardanoMainnet,
                                    mojom::AccountKind::kDerived, "0xabc"));
  EXPECT_DCHECK_DEATH(MakeAccountId(mojom::CoinType::DOT,
                                    mojom::KeyringId::kPolkadotMainnet,
                                    mojom::AccountKind::kDerived, "0xabc"));
  EXPECT_DCHECK_DEATH(MakeAccountId(mojom::CoinType::DOT,
                                    mojom::KeyringId::kPolkadotTestnet,
                                    mojom::AccountKind::kDerived, "0xabc"));
  EXPECT_DCHECK_DEATH(MakeAccountId(mojom::CoinType::DOT,
                                    mojom::KeyringId::kPolkadotImport,
                                    mojom::AccountKind::kDerived, "0xabc"));
  EXPECT_DCHECK_DEATH(MakeAccountId(mojom::CoinType::DOT,
                                    mojom::KeyringId::kPolkadotImportTestnet,
                                    mojom::AccountKind::kDerived, "0xabc"));
  static_assert(AllCoinsTested<7>());

  static_assert(AllKeyringsTested<20>());
}

TEST(CommonUtilsDeathTest, MakeIndexBasedAccountId) {
  // Coin differs
  for (const auto& coin : kAllCoins) {
    if (!IsDeprecatedAddressBasedCoin(coin)) {
      continue;
    }
    EXPECT_DCHECK_DEATH(MakeIndexBasedAccountId(
        coin, mojom::KeyringId::kBitcoin84, mojom::AccountKind::kDerived, 123));
  }

  // Keyring differs
  for (const auto& keyring : kAllKeyrings) {
    if (!IsDeprecatedAddressBasedKeyring(keyring)) {
      continue;
    }
    EXPECT_DCHECK_DEATH(MakeIndexBasedAccountId(
        mojom::CoinType::BTC, keyring, mojom::AccountKind::kDerived, 123));
  }
}

TEST(CommonUtils, MakeIndexBasedAccountId_BTC) {
  auto id = *MakeIndexBasedAccountId(mojom::CoinType::BTC,
                                     mojom::KeyringId::kBitcoin84,
                                     mojom::AccountKind::kDerived, 123);
  EXPECT_EQ(id.coin, mojom::CoinType::BTC);
  EXPECT_EQ(id.keyring_id, mojom::KeyringId::kBitcoin84);
  EXPECT_EQ(id.kind, mojom::AccountKind::kDerived);
  EXPECT_EQ(id.address, "");
  EXPECT_EQ(id.account_index, 123u);
  EXPECT_EQ(id.unique_key, "0_4_0_123");

  // Same AccountId
  EXPECT_EQ(id.unique_key, MakeIndexBasedAccountId(id.coin, id.keyring_id,
                                                   id.kind, id.account_index)
                               ->unique_key);

  // Keyring differs
  EXPECT_NE(id.unique_key, MakeIndexBasedAccountId(
                               id.coin, mojom::KeyringId::kBitcoin84Testnet,
                               id.kind, id.account_index)
                               ->unique_key);

  // Index differs
  EXPECT_NE(id.unique_key,
            MakeIndexBasedAccountId(id.coin, id.keyring_id, id.kind, 321)
                ->unique_key);

  EXPECT_TRUE(MakeIndexBasedAccountId(mojom::CoinType::BTC,
                                      mojom::KeyringId::kBitcoin84,
                                      mojom::AccountKind::kDerived, 123));

  // kImported is a valid kind.
  EXPECT_TRUE(MakeIndexBasedAccountId(mojom::CoinType::BTC,
                                      mojom::KeyringId::kBitcoinImport,
                                      mojom::AccountKind::kImported, 123));
  EXPECT_TRUE(MakeIndexBasedAccountId(mojom::CoinType::BTC,
                                      mojom::KeyringId::kBitcoinImportTestnet,
                                      mojom::AccountKind::kImported, 123));
  // kHardware is a valid kind.
  EXPECT_TRUE(MakeIndexBasedAccountId(mojom::CoinType::BTC,
                                      mojom::KeyringId::kBitcoinHardware,
                                      mojom::AccountKind::kHardware, 123));
  EXPECT_TRUE(MakeIndexBasedAccountId(mojom::CoinType::BTC,
                                      mojom::KeyringId::kBitcoinHardwareTestnet,
                                      mojom::AccountKind::kHardware, 123));
  static_assert(AllCoinsTested<7>());

  static_assert(AllKeyringsTested<20>());
}

TEST(CommonUtilsDeathTest, MakeIndexBasedAccountId_ZEC) {
  auto id = *MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                                     mojom::KeyringId::kZCashMainnet,
                                     mojom::AccountKind::kDerived, 123);
  EXPECT_EQ(id.coin, mojom::CoinType::ZEC);
  EXPECT_EQ(id.keyring_id, mojom::KeyringId::kZCashMainnet);
  EXPECT_EQ(id.kind, mojom::AccountKind::kDerived);
  EXPECT_EQ(id.address, "");
  EXPECT_EQ(id.account_index, 123u);
  EXPECT_EQ(id.unique_key, "133_6_0_123");

  // Keyring differs
  EXPECT_EQ("133_7_0_123",
            MakeIndexBasedAccountId(id.coin, mojom::KeyringId::kZCashTestnet,
                                    id.kind, id.account_index)
                ->unique_key);

  // Index differs
  EXPECT_EQ("133_6_0_321",
            MakeIndexBasedAccountId(id.coin, id.keyring_id, id.kind, 321)
                ->unique_key);

  // Imported not supported.
  EXPECT_DCHECK_DEATH(MakeIndexBasedAccountId(
      mojom::CoinType::ZEC, mojom::KeyringId::kZCashMainnet,
      mojom::AccountKind::kImported, 123));

  // Hardware not supported.
  EXPECT_DCHECK_DEATH(MakeIndexBasedAccountId(
      mojom::CoinType::ZEC, mojom::KeyringId::kZCashMainnet,
      mojom::AccountKind::kHardware, 123));
}

TEST(CommonUtilsDeathTest, MakeIndexBasedAccountId_ADA) {
  auto id = *MakeIndexBasedAccountId(mojom::CoinType::ADA,
                                     mojom::KeyringId::kCardanoMainnet,
                                     mojom::AccountKind::kDerived, 123);
  EXPECT_EQ(id.coin, mojom::CoinType::ADA);
  EXPECT_EQ(id.keyring_id, mojom::KeyringId::kCardanoMainnet);
  EXPECT_EQ(id.kind, mojom::AccountKind::kDerived);
  EXPECT_EQ(id.address, "");
  EXPECT_EQ(id.account_index, 123u);
  EXPECT_EQ(id.unique_key, "1815_12_0_123");

  // Keyring differs
  EXPECT_EQ("1815_13_0_123",
            MakeIndexBasedAccountId(id.coin, mojom::KeyringId::kCardanoTestnet,
                                    id.kind, id.account_index)
                ->unique_key);

  // Index differs
  EXPECT_EQ("1815_12_0_321",
            MakeIndexBasedAccountId(id.coin, id.keyring_id, id.kind, 321)
                ->unique_key);

  // Imported not supported.
  EXPECT_DCHECK_DEATH(MakeIndexBasedAccountId(
      mojom::CoinType::ADA, mojom::KeyringId::kCardanoMainnet,
      mojom::AccountKind::kImported, 123));

  // Hardware not supported.
  EXPECT_DCHECK_DEATH(MakeIndexBasedAccountId(
      mojom::CoinType::ADA, mojom::KeyringId::kCardanoMainnet,
      mojom::AccountKind::kHardware, 123));
}

TEST(CommonUtils, CoinSupportsDapps) {
  auto supported_coins = [] {
    std::vector<mojom::CoinType> coins;
    for (auto coin : kAllCoins) {
      if (CoinSupportsDapps(coin)) {
        coins.push_back(coin);
      }
    }
    return coins;
  };

  using enum mojom::CoinType;
  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndDisableFeature(features::kBraveWalletPolkadotFeature);
    EXPECT_THAT(supported_coins(),
                testing::UnorderedElementsAre(ETH, SOL, ADA));
  }

  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletPolkadotFeature,
        {{"polkadot_dapp_support", "false"}});
    EXPECT_THAT(supported_coins(),
                testing::UnorderedElementsAre(ETH, SOL, ADA));
  }

  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletPolkadotFeature,
        {{"polkadot_dapp_support", "true"}});
    EXPECT_THAT(supported_coins(),
                testing::UnorderedElementsAre(ETH, SOL, ADA, DOT));
  }
}

TEST(CommonUtils, IsDeprecatedAddressBasedCoin) {
  for (auto coin : kAllCoins) {
    if (coin == mojom::CoinType::ETH || coin == mojom::CoinType::SOL ||
        coin == mojom::CoinType::FIL) {
      EXPECT_TRUE(IsDeprecatedAddressBasedCoin(coin));
    } else {
      EXPECT_FALSE(IsDeprecatedAddressBasedCoin(coin));
    }
  }
}

TEST(CommonUtils, IsDeprecatedAddressBasedKeyring) {
  for (auto keyring_id : kAllKeyrings) {
    if (keyring_id == mojom::KeyringId::kDefault ||
        keyring_id == mojom::KeyringId::kSolana ||
        keyring_id == mojom::KeyringId::kFilecoin ||
        keyring_id == mojom::KeyringId::kFilecoinTestnet) {
      EXPECT_TRUE(IsDeprecatedAddressBasedKeyring(keyring_id));
    } else {
      EXPECT_FALSE(IsDeprecatedAddressBasedKeyring(keyring_id));
    }
  }
}

TEST(CommonUtils, GetNetworkForZCashKeyring) {
  EXPECT_EQ(mojom::kZCashMainnet,
            GetNetworkForZCashKeyring(mojom::KeyringId::kZCashMainnet));
  EXPECT_EQ(mojom::kZCashTestnet,
            GetNetworkForZCashKeyring(mojom::KeyringId::kZCashTestnet));
}

TEST(CommonUtils, GetNetworkForZCashAccount) {
  auto mainnet_account = MakeIndexBasedAccountId(
      mojom::CoinType::ZEC, mojom::KeyringId::kZCashMainnet,
      mojom::AccountKind::kDerived, 0);
  EXPECT_EQ(mojom::kZCashMainnet, GetNetworkForZCashAccount(mainnet_account));

  auto testnet_account = MakeIndexBasedAccountId(
      mojom::CoinType::ZEC, mojom::KeyringId::kZCashTestnet,
      mojom::AccountKind::kDerived, 0);
  EXPECT_EQ(mojom::kZCashTestnet, GetNetworkForZCashAccount(testnet_account));
}

TEST(CommonUtils, GetNetworkForBitcoinKeyring) {
  EXPECT_EQ(mojom::kBitcoinMainnet,
            GetNetworkForBitcoinKeyring(mojom::KeyringId::kBitcoin84));
  EXPECT_EQ(mojom::kBitcoinTestnet,
            GetNetworkForBitcoinKeyring(mojom::KeyringId::kBitcoin84Testnet));
}

TEST(CommonUtils, GetNetworkForBitcoinAccount) {
  EXPECT_EQ(mojom::kBitcoinMainnet,
            GetNetworkForBitcoinAccount(MakeIndexBasedAccountId(
                mojom::CoinType::BTC, mojom::KeyringId::kBitcoin84,
                mojom::AccountKind::kDerived, 123)));
  EXPECT_EQ(mojom::kBitcoinTestnet,
            GetNetworkForBitcoinAccount(MakeIndexBasedAccountId(
                mojom::CoinType::BTC, mojom::KeyringId::kBitcoin84Testnet,
                mojom::AccountKind::kDerived, 123)));
}

TEST(CommonUtils, IsSnapFeatureEnabled) {
#if BUILDFLAG(ENABLE_SNAP)
  {
    base::test::ScopedFeatureList enabled;
    enabled.InitAndEnableFeature(features::kBraveWalletSnapFeature);
    EXPECT_TRUE(IsSnapFeatureEnabled());
  }
  {
    base::test::ScopedFeatureList disabled;
    disabled.InitAndDisableFeature(features::kBraveWalletSnapFeature);
    EXPECT_FALSE(IsSnapFeatureEnabled());
  }
#else
  EXPECT_FALSE(IsSnapFeatureEnabled());
#endif
}

TEST(CommonUtils, IsValidDappOrigin) {
  EXPECT_TRUE(IsValidDappOrigin(
      url::Origin::CreateFromNormalizedTuple("https", "a.com", 443)));
  EXPECT_TRUE(IsValidDappOrigin(
      url::Origin::CreateFromNormalizedTuple("https", "a.com", 8443)));
  EXPECT_TRUE(IsValidDappOrigin(
      url::Origin::CreateFromNormalizedTuple("http", "a.com", 80)));
  EXPECT_TRUE(IsValidDappOrigin(
      url::Origin::CreateFromNormalizedTuple("http", "localhost", 80)));

  // Opaque origins, including the one a sandboxed frame without
  // allow-same-origin gets.
  EXPECT_FALSE(IsValidDappOrigin(url::Origin()));
  EXPECT_FALSE(IsValidDappOrigin(
      url::Origin::CreateFromNormalizedTuple("https", "a.com", 443)
          .DeriveNewOpaqueOrigin()));

  // Non-HTTP(S) schemes.
  EXPECT_FALSE(IsValidDappOrigin(
      url::Origin::CreateFromNormalizedTuple("wss", "a.com", 443)));
  EXPECT_FALSE(IsValidDappOrigin(
      url::Origin::CreateFromNormalizedTuple("chrome", "wallet", 0)));
  EXPECT_FALSE(IsValidDappOrigin(
      url::Origin::CreateFromNormalizedTuple("chrome-extension", "abc", 0)));
  EXPECT_FALSE(
      IsValidDappOrigin(url::Origin::CreateFromNormalizedTuple("file", "", 0)));
}

}  // namespace brave_wallet
