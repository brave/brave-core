/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/common/zcash_utils.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_wallet {

namespace {

// https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L24
constexpr char kUnifiedAddressWithUnsupportedReceiver[] =
    "u1ln90fvpdtyjapnsqpa2xjsarmhu3k2qvdr6uc6upurnuvzh382jzmfyw40yu8avd2lj7"
    "arvq57n0qmryy0flp7tm0fw05h366587mzzwwrls85da6l2sr7tuazmv5s02avxaxrl4j7"
    "pau0u9xyp470y9hkca5m9g4735208w6957p82lxajzq4l2pqkam86y6jfx8cd8ecw2e05q"
    "nh0qq95dr09sgz9hqmflzac7hsxj47yvjd69ej06ewdg97wsu2x9wg3ahfh6s4nvk65elw"
    "cu5wl092ta38028p4lc2d6l7ea63s6uh4ek0ry9lg50acxuw2sdv02jh90tzh783d59gne"
    "u8ue3wqefjmtndyquwq9kkxaedhtqh2yyjew93ua38vp8uchug0q7kg7qvp4l65t9yqaz2"
    "w2p";

struct ShieldedReceiverVector {
  std::string_view sapling;
  std::string_view orchard;
};

constexpr ShieldedReceiverVector kShieldedReceiverVectors[] = {
    // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L6
    {"9f6e0bf90a18fc0b9b83ae9f23ad4358648638482b5def8975635b66fd8a7083"
     "35f9235a3186ec0f033f84",
     "cecbe5e689a453a3fe10ccf7617e6c1fb382819d7fc9200a1f42092ac84a3037"
     "8f8c1fb90dff71a6d5042d"},
    // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L7
    {"e1adf156a07d56bcac91bdb2f7bb3ea7c44569dcfee54273c09e8065807b6823"
     "faa94a77219554d0f6e017",
     "24f8a60cbd97e012618d56054ad39241411a28fdd50ee35efa91152f60d5fa211"
     "72e5d458ddbcb6b709896"},
    // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L8
    {"60ba572f8e379312d86897025decdd64b4b95e2c4afa9d13726b8cc393edb498"
     "8c51b976028f890f108bd2",
     "1f24294ed1b405c7b3b1c3f13db5b9b27b5d0f2aca9d589a69e5be00eb978621"
     "e6776e87ea326d47a34c1a"},
    // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L9
    {"88533c398a49c2513dc85162bf220abaf47dc983f14e908ddaaa7322dba16531"
     "bc62efe750fe575c8d149b",
     "953f3c78d103c32b60559299462ebb27348964b892acad10482fe502c99f0d524"
     "959ba7be4f188e3a27138"},
    // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L10
    {"616fe1a9d887148d6ca10f48ccd92d0dcad24f7c4c9d73ee8122b1766459b04"
     "dac4dc07e80edb9d229bbbc",
     "cc802699330bc4748e34dd598c7124e72299e6a6d5bcc32e90409c8024868b270"
     "5aadfab6068d458f69b0c"},
    // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L11
    {"9304f6e3c889829a0a48f2ebdc0803bbbd393ebf4264e45cb7db793e9376fa8"
     "5ddf31f5024e0bf796672be",
     "3ed501c9c63abaf4d0136821f9647e764555a47033ad91d734df12d046c969751"
     "330bbf493a241ec4b88bc"},
};

// Re-encodings of the P2PKH + Orchard mainnet address
// https://github.com/zcash/librustzcash/blob/zcash_address-0.3.1/components/zcash_address/src/kind/unified/address/test_vectors.rs#L472
// with one receiver change each. Sapling bytes are kShieldedReceiverVectors[0].
constexpr char kTransparentAddressOfModifiedUnifiedAddresses[] =
    "t1T7xnqdGvZnrWmJTNuDynUtaaxKhypPtEo";
// Orchard, P2PKH.
constexpr char kOutOfOrderUnifiedAddress[] =
    "u1exk33dqecpf06urjymt2nlzpp3mcx4n3td9d4cczmpp5rystm9edk4dh22d6pn4fyued"
    "mtvap4m4h29ly8u75n2p7f4m972w0wjzexuyqpt0rpu23pk7kh5qtjepeluxlcqjv58j74"
    "5";
// P2PKH, Sapling (42 bytes), Orchard.
constexpr char kShortSaplingUnifiedAddress[] =
    "u12zncxvj7q0wqszlqlgfg7jf2jxcujlm5pxqlxqgd7pv9ajz5d9jshyh7zgtgzqa0rduw"
    "9tzvejehddq2juw0jj7fka6llh932ycqjnavymug605w25xzeqfr52uj5qmq2ex9dad8wn"
    "ha4jzfuuj4ngg2khp5sp2s5a0qp055pj32ndg6zg2v520dptnakr6ljccruxnqgywqculd"
    "ap";
// P2PKH, Sapling (43 bytes), Orchard.
constexpr char kValidSaplingUnifiedAddress[] =
    "u1cagzqsrhnvkkqlq4jftslgl9nf570ukgwux25208x5ajv6456acudptmt2kw45ypz8fg"
    "y8w6au00we6yymha6ce0e7l0w37nm8c037gqq6deq5jyzw02an5uzemtrdf5mplwwds2nr"
    "0d0szj7qxqxj6frh6lfd9uc76rg9mw59smmsa54het5zudh5uzey38znjaqdyl3khwvj54"
    "hfu";
// P2PKH, Orchard, unknown typecode 0xFFFA (32 bytes).
constexpr char kUnknownTypecodeUnifiedAddress[] =
    "u1vn09wllq9xkkzxc8kxpf0qufk65rgtzjqd6exmypjtemz0duk6hzj5jlv0x42ek9q6nx"
    "g4dvp3jdmca3gue4y25dxwr0lx8a2cczlnuuknvsfmk9a62ztcdkhmn6tz0xcsl87dedaa"
    "2esw443yg3kh9g0srma5p9srf909pnxd23n83ljf0mfkxyx0wmyps6pn94a";

}  // namespace

TEST(ZCashUtilsUnitTest, ValidateShieldedReceivers) {
  for (const auto& vector : kShieldedReceiverVectors) {
    SCOPED_TRACE(vector.sapling);
    std::vector<uint8_t> sapling;
    std::vector<uint8_t> orchard;
    ASSERT_TRUE(base::HexStringToBytes(vector.sapling, &sapling));
    ASSERT_TRUE(base::HexStringToBytes(vector.orchard, &orchard));
    EXPECT_TRUE(ValidateSaplingReceiver(sapling));
    EXPECT_TRUE(ValidateOrchardReceiver(orchard));
  }
}

TEST(ZCashUtilsUnitTest, RejectInvalidOrchardReceivers) {
  // Mutations of the first receiver:
  // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L6
  std::vector<uint8_t> receiver;
  ASSERT_TRUE(
      base::HexStringToBytes(kShieldedReceiverVectors[0].orchard, &receiver));
  ASSERT_TRUE(ValidateOrchardReceiver(receiver));
  EXPECT_FALSE(ValidateOrchardReceiver(base::span(receiver).first<42>()));

  auto oversized = receiver;
  oversized.push_back(0);
  EXPECT_FALSE(ValidateOrchardReceiver(oversized));

  auto key = base::span(receiver).last<32>();
  std::ranges::fill(key, uint8_t{0});  // Pallas identity.
  EXPECT_FALSE(ValidateOrchardReceiver(receiver));
  std::ranges::fill(key, uint8_t{0xff});  // Non-canonical field encoding.
  EXPECT_FALSE(ValidateOrchardReceiver(receiver));
}

TEST(ZCashUtilsUnitTest, RejectInvalidSaplingReceivers) {
  // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L6
  std::vector<uint8_t> receiver;
  ASSERT_TRUE(
      base::HexStringToBytes(kShieldedReceiverVectors[0].sapling, &receiver));
  ASSERT_TRUE(ValidateSaplingReceiver(receiver));
  EXPECT_FALSE(ValidateSaplingReceiver(base::span(receiver).first<42>()));

  receiver.push_back(0);
  EXPECT_FALSE(ValidateSaplingReceiver(receiver));
}

TEST(ZCashUtilsUnitTest, ValidateTransparentRecepientAddress) {
  EXPECT_TRUE(ValidateTransparentRecipientAddress(
                  false, "t1Hsc1LR8yKnbbe3twRp88p6vFfC5t7DLbs")
                  .has_value());

  {
    auto result = ValidateTransparentRecipientAddress(
        true, "t1Hsc1LR8yKnbbe3twRp88p6vFfC5t7DLbs");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(),
              mojom::ZCashAddressError::kInvalidAddressNetworkMismatch);
  }

  {
    auto result = ValidateTransparentRecipientAddress(
        true,
        "u1fl5mprj0t9p4jg92hjjy8q5myvwc60c9wv0xachauqpn3c3k4xwzlaueafq2"
        "7dcg7tzzzaz5jl8tyj93wgs983y0jq0qfhzu6n4r8rakpv5f4gg2lrw4z6pyqq"
        "crcqx04d38yunc6je");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(),
              mojom::ZCashAddressError::kInvalidAddressNetworkMismatch);
  }

  {
    auto result = ValidateTransparentRecipientAddress(
        false,
        "u1fl5mprj0t9p4jg92hjjy8q5myvwc60c9wv0xachauqpn3c3k4xwzlaueafq2"
        "7dcg7tzzzaz5jl8tyj93wgs983y0jq0qfhzu6n4r8rakpv5f4gg2lrw4z6pyqq"
        "crcqx04d38yunc6je");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(
        result.error(),
        mojom::ZCashAddressError::kInvalidUnifiedAddressMissingOrchardPart);
  }

  {
    auto result = ValidateTransparentRecipientAddress(
        false,
        "u1ay3aawlldjrmxqnjf5medr5ma6p3acnet464ht8lmwplq5cd3ugytcmlf96rrmtgwl"
        "dc75x94qn4n8pgen36y8tywlq6yjk7lkf3fa8wzjrav8z2xpxqnrnmjxh8tmz6jhfh42"
        "5t7f3vy6p4pd3zmqayq49efl2c4xydc0gszg660q9p");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(
        result.error(),
        mojom::ZCashAddressError::kInvalidUnifiedAddressMissingTransparentPart);
  }
}

TEST(ZCashUtilsUnitTest, ValidateOrchardRecipientAddress) {
  auto orchard_raw_bytes = OrchardAddrRawPart(
      {0xce, 0xcb, 0xe5, 0xe6, 0x89, 0xa4, 0x53, 0xa3, 0xfe, 0x10, 0xcc,
       0xf7, 0x61, 0x7e, 0x6c, 0x1f, 0xb3, 0x82, 0x81, 0x9d, 0x7f, 0xc9,
       0x20, 0x0a, 0x1f, 0x42, 0x09, 0x2a, 0xc8, 0x4a, 0x30, 0x37, 0x8f,
       0x8c, 0x1f, 0xb9, 0x0d, 0xff, 0x71, 0xa6, 0xd5, 0x04, 0x2d});

  auto mainnet_addr = GetOrchardUnifiedAddress(orchard_raw_bytes, false);
  ASSERT_TRUE(mainnet_addr.has_value());
  EXPECT_TRUE(
      ValidateOrchardRecipientAddress(false, *mainnet_addr).has_value());
  auto testnet_addr = GetOrchardUnifiedAddress(orchard_raw_bytes, true);
  ASSERT_TRUE(testnet_addr.has_value());
  EXPECT_TRUE(ValidateOrchardRecipientAddress(true, *testnet_addr).has_value());

  {
    auto result = ValidateOrchardRecipientAddress(
        false,
        "utest10c5kutapazdnf8ztl3pu43nkfsjx89fy3uuff8tsmxm6s86j37pe7uz9"
        "4z5jhkl49pqe8yz75rlsaygexk6jpaxwx0esjr8wm5ut7d5s");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(),
              mojom::ZCashAddressError::kInvalidAddressNetworkMismatch);
  }

  {
    auto result = ValidateOrchardRecipientAddress(
        false,
        "u1qxqf8ctkxlsdh7xdcgkdtyw4mku7dxma8tsz45xd6ttgs322gdk7kazg3sdn"
        "52z7na3tzcrzf7lt3xrdtfp9d4pccderalchvvxk8hghduxrky5guzqlw65fmg"
        "p6x7aj4k8v5jkgwuw");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(
        result.error(),
        mojom::ZCashAddressError::kInvalidUnifiedAddressMissingOrchardPart);
  }

  auto result = ValidateOrchardRecipientAddress(false, "vv");
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error(), mojom::ZCashAddressError::kInvalidUnifiedAddress);
}

TEST(ZCashUtilsUnitTest, PubkeyToTransparentAddress) {
  {
    auto pubkey = PrefixedHexStringToBytes(
        "0x0248e93db0ad3e748f02688fdbbad77aafdf0cf2dfb9c7d6db42808cc7e5603d9a");
    ASSERT_TRUE(pubkey.has_value());
    EXPECT_EQ("t1MmQ8PGfRygwhSK6qyianhMtb5tixuK8ZS",
              PubkeyToTransparentAddress(*pubkey, false));
  }

  {
    auto pubkey = PrefixedHexStringToBytes(
        "0x035df6f58fd110b989eaa28659ea5c4cab33545d313061f713a9d726c24eb83430");
    ASSERT_TRUE(pubkey.has_value());
    EXPECT_EQ("t1PycYmkim4L4PQyipovyHyAmiCS8z7Xwxq",
              PubkeyToTransparentAddress(*pubkey, false));
  }

  {
    auto pubkey = PrefixedHexStringToBytes(
        "0x02c45d998fedfdad735c064f860d99c79b80620c04d7d3dbf0307c7cfe24567f84");
    ASSERT_TRUE(pubkey.has_value());
    EXPECT_EQ("t1WU75sSfiPbK5ez33uuhEbd9ZD3XNCxMRj",
              PubkeyToTransparentAddress(*pubkey, false));
  }

  {
    auto pubkey = PrefixedHexStringToBytes(
        "0x03b3d315d9599c38d91265ac67c60200dc5d87878217c6007c74d18459f43c64a2");
    ASSERT_TRUE(pubkey.has_value());
    EXPECT_EQ("t1g2srkA6K4M6oVAaeuJdZMi4JRYev25G1J",
              PubkeyToTransparentAddress(*pubkey, false));
  }

  // https://github.com/zcash/zcash-android-wallet-sdk/blob/57f3b7ada6381dcf67b072c84d2f24a6d331045f/sdk-lib/src/androidTest/java/cash/z/ecc/android/sdk/jni/TransparentTest.kt#L49
  {
    auto pubkey = PrefixedHexStringToBytes(
        "0x03b1d7fb28d17c125b504d06b1530097e0a3c76ada184237e3bc0925041230a5af");
    ASSERT_TRUE(pubkey.has_value());
    EXPECT_EQ("t1PKtYdJJHhc3Pxowmznkg7vdTwnhEsCvR4",
              PubkeyToTransparentAddress(*pubkey, false));
  }
}

TEST(ZCashUtilsUnitTest, PubkeyHashToTransparentAddress) {
  EXPECT_FALSE(
      PubkeyHashToTransparentAddress(std::vector<uint8_t>(19, 0), false));
  EXPECT_FALSE(
      PubkeyHashToTransparentAddress(std::vector<uint8_t>(21, 0), false));
  // https://github.com/zcash/librustzcash/blob/zcash_address-0.3.1/components/zcash_address/src/encoding.rs#L243
  EXPECT_EQ("t1Hsc1LR8yKnbbe3twRp88p6vFfC5t7DLbs",
            PubkeyHashToTransparentAddress(std::vector<uint8_t>(20, 0), false));
}

TEST(ZCashUtilsUnitTest, ExtractTransparentPart) {
  // A transparent receiver is not extracted if the address has no Orchard.
  // https://github.com/Electric-Coin-Company/zcash-android-wallet-sdk/blob/v2.0.6/sdk-incubator-lib/src/main/java/cash/z/ecc/android/sdk/fixture/WalletFixture.kt
  {
    EXPECT_FALSE(ExtractTransparentPart(
                     "u1lmy8anuylj33arxh3sx7ysq54tuw7zehsv6pdeeaqlrhkjhm3uvl"
                     "9egqxqfd7hcsp3mszp6jxxx0gsw0ldp5wyu95r4mfzlueh8h5xhrjq"
                     "gz7xtxp3hvw45dn4gfrz5j54ryg6reyf0",
                     false)
                     .has_value());
  }

  // https://github.com/zcash/librustzcash/blob/zcash_address-0.3.1/components/zcash_address/src/kind/unified/address/test_vectors.rs#L981
  {
    auto transparent_part = ExtractTransparentPart(
        "u1ap7zakdnuefrgdglr334cw62hnqjkhr65t7tketyym0amkhdvyedpucuyxwu9z2te5vp"
        "0jf75jgsm36d7r09h6z3qe5rkgd8y28er6fz8z5rckspevxnx4y9wfk49njpcujh5gle7m"
        "fan90m9tt9a2gltyh8hx27cwt7h6u8ndmzhtk8qrq8hjytnakjqm0n658llh4z0277cyl2"
        "rcu",
        false);
    EXPECT_EQ(
        PubkeyHashToTransparentAddress(
            std::vector<uint8_t>({0xf1, 0xbc, 0x3d, 0x72, 0x61, 0xbf, 0x77,
                                  0xfe, 0x80, 0x8e, 0x2b, 0x71, 0x78, 0x98,
                                  0x1c, 0x7c, 0xfe, 0x55, 0x70, 0xfd}),
            false),
        transparent_part);
  }

  // Duplicate transparent receivers invalidate the entire address.
  {
    auto transparent_part = ExtractTransparentPart(
        "u1gfg995k4rre49al7x6m2u0t6rfhyjaecw9duhsmn4f7mdqeavfc3crny504e69yers2e"
        "7fzy8fwet0r0pt4wkdfs794ycqrvhe2hc97tkevpjr8rh3uenj3kz3rdqy78hmsmsx69dw"
        "raxwgy42xuhjh249uckn2elfwwhg36t7f9ms",
        false);
    EXPECT_FALSE(transparent_part);
  }

  // No transparent addresses
  // https://github.com/zcash/librustzcash/blob/zcash_primitives-0.13.0/components/zcash_address/src/kind/unified/address/test_vectors.rs#L149
  {
    EXPECT_FALSE(
        ExtractTransparentPart(
            "u19a4vmx7ysmtavmnaz4d2dgl9pyshexw35rl5ezg5dkkxktg08p42lng7kf9hqtn2"
            "fhr63qzyhe8gtnvgtfl9yvne46x6zfzwgedx7c0chnrxty0k5r5qqph8k02zs8e3ke"
            "ul9vj8myju7rvqgjaysa9kt0fucxpzuky6kf0pjgy0a6hx",
            false)
            .has_value());
  }

  // Testnet
  {
    auto transparent_part = ExtractTransparentPart(
        "utest17wq2drpnaz8gzruzhjcmgq6hvlpj0lx7hmvrrq5wmaezwkf0hykr4delx3"
        "v5g4cqsxh4wazxa7l0tpm7zn24hjnaarxrxzupn38l2efz2ghdnyjjhtvha0vtzr"
        "anm333qykxyy92dqn",
        true);
    EXPECT_EQ("tmUcrcczSMHSw1QX8qzainRAzmgay8xHNbK", transparent_part);
  }

  // Wrong unified address
  {
    EXPECT_FALSE(ExtractTransparentPart("u1xxx", false).has_value());
    EXPECT_FALSE(ExtractTransparentPart("u0000", false).has_value());
    EXPECT_FALSE(ExtractTransparentPart("", false).has_value());
  }
}

TEST(ZCashUtilsUnitTest, RejectMalformedOrchardUnifiedAddress) {
  const auto invalid_orchard =
      GetOrchardUnifiedAddress(OrchardAddrRawPart{}, /*testnet=*/false);
  ASSERT_TRUE(invalid_orchard);
  auto result = ParseZCashUnifiedAddress(*invalid_orchard, false);
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error(), mojom::ZCashAddressError::kInvalidUnifiedAddress);
  EXPECT_FALSE(GetOrchardRawBytes(*invalid_orchard, false));
  EXPECT_FALSE(GetTransparentRawBytes(*invalid_orchard, false));
}

TEST(ZCashUtilsUnitTest, RejectIncorrectUnifiedReceiverSizes) {
  std::vector<uint8_t> orchard;
  ASSERT_TRUE(
      base::HexStringToBytes(kShieldedReceiverVectors[0].orchard, &orchard));
  for (auto type : {ZCashAddrType::kP2PKH, ZCashAddrType::kP2PSH,
                    ZCashAddrType::kOrchard}) {
    SCOPED_TRACE(type);
    std::vector<ParsedAddress> parts;
    if (type != ZCashAddrType::kOrchard) {
      parts.emplace_back(type, std::vector<uint8_t>(20));
    }
    parts.emplace_back(ZCashAddrType::kOrchard, orchard);

    const auto valid_address = GetMergedUnifiedAddress(parts, false);
    ASSERT_TRUE(valid_address);
    EXPECT_TRUE(ParseZCashUnifiedAddress(*valid_address, false).has_value());

    for (bool oversized : {false, true}) {
      SCOPED_TRACE(oversized);
      auto invalid_parts = parts;
      auto& bytes = invalid_parts.front().second;
      if (oversized) {
        bytes.push_back(0);
      } else {
        bytes.pop_back();
      }
      const auto address = GetMergedUnifiedAddress(invalid_parts, false);
      ASSERT_TRUE(address);
      const auto result = ParseZCashUnifiedAddress(*address, false);
      ASSERT_FALSE(result.has_value());
      EXPECT_EQ(result.error(),
                mojom::ZCashAddressError::kInvalidUnifiedAddress);
    }
  }
}

TEST(ZCashUtilsUnitTest, RejectBothTransparentUnifiedReceivers) {
  std::vector<uint8_t> orchard;
  ASSERT_TRUE(
      base::HexStringToBytes(kShieldedReceiverVectors[0].orchard, &orchard));
  const auto address = GetMergedUnifiedAddress(
      {{ZCashAddrType::kP2PKH, std::vector<uint8_t>(20)},
       {ZCashAddrType::kP2PSH, std::vector<uint8_t>(20)},
       {ZCashAddrType::kOrchard, orchard}},
      false);
  ASSERT_TRUE(address);
  const auto result = ParseZCashUnifiedAddress(*address, false);
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error(), mojom::ZCashAddressError::kInvalidUnifiedAddress);
}

TEST(ZCashUtilsUnitTest, RejectOutOfOrderUnifiedReceivers) {
  // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L9
  constexpr std::string_view kAddress =
      "u1ay3aawlldjrmxqnjf5medr5ma6p3acnet464ht8lmwplq5cd3"
      "ugytcmlf96rrmtgwldc75x94qn4n8pgen36y8tywlq6yjk7lkf3"
      "fa8wzjrav8z2xpxqnrnmjxh8tmz6jhfh425t7f3vy6p4pd3zmqa"
      "yq49efl2c4xydc0gszg660q9p";
  auto parts = ParseZCashUnifiedAddress(kAddress, false);
  ASSERT_TRUE(parts.has_value());
  ASSERT_EQ(parts->size(), 2u);
  ASSERT_EQ(parts->front().first, ZCashAddrType::kSapling);
  ASSERT_EQ(parts->back().first, ZCashAddrType::kOrchard);
  std::ranges::reverse(*parts);
  auto address = GetMergedUnifiedAddress(*parts, false);
  ASSERT_TRUE(address);
  auto result = ParseZCashUnifiedAddress(*address, false);
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error(), mojom::ZCashAddressError::kInvalidUnifiedAddress);
  EXPECT_FALSE(GetOrchardRawBytes(*address, false));
}

TEST(ZCashUtilsUnitTest, RejectDuplicateUnifiedReceivers) {
  std::vector<uint8_t> sapling;
  std::vector<uint8_t> orchard;
  ASSERT_TRUE(
      base::HexStringToBytes(kShieldedReceiverVectors[0].sapling, &sapling));
  ASSERT_TRUE(
      base::HexStringToBytes(kShieldedReceiverVectors[0].orchard, &orchard));
  const std::vector<uint8_t> transparent(20);

  // Repeated typecodes are rejected even when an Orchard receiver is present.
  const std::vector<std::vector<ParsedAddress>> cases = {
      {{ZCashAddrType::kP2PKH, transparent},
       {ZCashAddrType::kP2PKH, transparent},
       {ZCashAddrType::kOrchard, orchard}},
      {{ZCashAddrType::kP2PSH, transparent},
       {ZCashAddrType::kP2PSH, transparent},
       {ZCashAddrType::kOrchard, orchard}},
      {{ZCashAddrType::kSapling, sapling},
       {ZCashAddrType::kSapling, sapling},
       {ZCashAddrType::kOrchard, orchard}},
      {{ZCashAddrType::kOrchard, orchard}, {ZCashAddrType::kOrchard, orchard}},
  };
  for (const auto& parts : cases) {
    std::string trace;
    for (const auto& part : parts) {
      trace += base::NumberToString(static_cast<int>(part.first));
    }
    SCOPED_TRACE(trace);
    const auto address = GetMergedUnifiedAddress(parts, false);
    ASSERT_TRUE(address);
    const auto result = ParseZCashUnifiedAddress(*address, false);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), mojom::ZCashAddressError::kInvalidUnifiedAddress);
  }
}

TEST(ZCashUtilsUnitTest, RejectMisorderedUnifiedReceiverPermutations) {
  std::vector<uint8_t> sapling;
  std::vector<uint8_t> orchard;
  ASSERT_TRUE(
      base::HexStringToBytes(kShieldedReceiverVectors[0].sapling, &sapling));
  ASSERT_TRUE(
      base::HexStringToBytes(kShieldedReceiverVectors[0].orchard, &orchard));
  const std::vector<uint8_t> transparent(20);

  const auto canonical =
      GetMergedUnifiedAddress({{ZCashAddrType::kP2PKH, transparent},
                               {ZCashAddrType::kSapling, sapling},
                               {ZCashAddrType::kOrchard, orchard}},
                              false);
  ASSERT_TRUE(canonical);
  EXPECT_TRUE(ParseZCashUnifiedAddress(*canonical, false).has_value());

  const std::vector<std::vector<ParsedAddress>> cases = {
      // P2SH before P2PKH.
      {{ZCashAddrType::kP2PSH, transparent},
       {ZCashAddrType::kP2PKH, transparent},
       {ZCashAddrType::kOrchard, orchard}},
      // Sapling before a transparent receiver.
      {{ZCashAddrType::kSapling, sapling},
       {ZCashAddrType::kP2PKH, transparent},
       {ZCashAddrType::kOrchard, orchard}},
      // Orchard before P2PKH.
      {{ZCashAddrType::kOrchard, orchard},
       {ZCashAddrType::kP2PKH, transparent}},
      // P2PKH + Sapling + Orchard reversed.
      {{ZCashAddrType::kOrchard, orchard},
       {ZCashAddrType::kSapling, sapling},
       {ZCashAddrType::kP2PKH, transparent}},
      // Transparent receiver repeated after Sapling.
      {{ZCashAddrType::kP2PKH, transparent},
       {ZCashAddrType::kSapling, sapling},
       {ZCashAddrType::kP2PKH, transparent},
       {ZCashAddrType::kOrchard, orchard}},
  };
  for (const auto& parts : cases) {
    std::string trace;
    for (const auto& part : parts) {
      trace += base::NumberToString(static_cast<int>(part.first));
    }
    SCOPED_TRACE(trace);
    const auto address = GetMergedUnifiedAddress(parts, false);
    ASSERT_TRUE(address);
    const auto result = ParseZCashUnifiedAddress(*address, false);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), mojom::ZCashAddressError::kInvalidUnifiedAddress);
  }
}

TEST(ZCashUtilsUnitTest, UnifiedRecipientAddressCase) {
  // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L6
  constexpr char kAddress[] =
      "u1pg2aaph7jp8rpf6yhsza25722sg5fcn3vaca6ze27hqjw7jvvhhuxkpcg0ge9xh6drsg"
      "dkda8qjq5chpehkcpxf87rnjryjqwymdheptpvnljqqrjqzjwkc2ma6hcq666kgwfytxwac"
      "8eyex6ndgr6ezte66706e3vaqrd25dzvzkc69kw0jgywtd0cmq52q5lkw6uh7hyvzjse8ks"
      "x";
  const std::string uppercase = base::ToUpperASCII(kAddress);
  EXPECT_TRUE(
      ValidateTransparentRecipientAddress(false, uppercase).has_value());
  EXPECT_TRUE(ValidateOrchardRecipientAddress(false, uppercase).has_value());

  std::string mixed_case = uppercase;
  mixed_case[0] = 'u';
  auto result = ValidateTransparentRecipientAddress(false, mixed_case);
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error(), mojom::ZCashAddressError::kInvalidUnifiedAddress);
}

TEST(ZCashUtilsUnitTest, SaplingReceiverValidation) {
  std::vector<uint8_t> sapling;
  std::vector<uint8_t> orchard;
  ASSERT_TRUE(
      base::HexStringToBytes(kShieldedReceiverVectors[0].sapling, &sapling));
  ASSERT_TRUE(
      base::HexStringToBytes(kShieldedReceiverVectors[0].orchard, &orchard));
  const std::vector<ParsedAddress> parts = {{ZCashAddrType::kSapling, sapling},
                                            {ZCashAddrType::kOrchard, orchard}};
  const auto valid_address = GetMergedUnifiedAddress(parts, false);
  ASSERT_TRUE(valid_address);

  auto short_receiver = parts;
  short_receiver.front().second.pop_back();
  auto long_receiver = parts;
  long_receiver.front().second.push_back(0);
  const auto short_address = GetMergedUnifiedAddress(short_receiver, false);
  const auto long_address = GetMergedUnifiedAddress(long_receiver, false);
  ASSERT_TRUE(short_address);
  ASSERT_TRUE(long_address);

  auto mixed_receivers = parts;
  mixed_receivers.emplace(mixed_receivers.begin(), ZCashAddrType::kP2PKH,
                          std::vector<uint8_t>(20));
  const auto mixed_address = GetMergedUnifiedAddress(mixed_receivers, false);
  ASSERT_TRUE(mixed_address);

  const auto expect_parses = [](std::string_view address, bool valid) {
    SCOPED_TRACE(address);
    auto result = ParseZCashUnifiedAddress(address, false);
    ASSERT_EQ(result.has_value(), valid);
    if (!valid) {
      EXPECT_EQ(result.error(),
                mojom::ZCashAddressError::kInvalidUnifiedAddress);
    }
  };
  expect_parses(*valid_address, true);
  expect_parses(*short_address, false);
  expect_parses(*long_address, false);
  EXPECT_EQ(ExtractTransparentPart(*mixed_address, false),
            PubkeyHashToTransparentAddress(std::vector<uint8_t>(20), false));
}

TEST(ZCashUtilsUnitTest, GetOrchardRawBytes) {
  // https://github.com/zcash/librustzcash/blob/zcash_address-0.3.1/components/zcash_address/src/kind/unified/address/test_vectors.rs#L832
  {
    auto orchard_raw_bytes = GetOrchardRawBytes(
        "u1a84vn0qes8q3jhk7zxs2whd2p922far8kztqdapergs5ej8rarn53v5ddnd6t7e3l5ef"
        "haefrhkptatnzq565nrpvf7kn2787gdvervmk08azp4qgehaew2zplkxkkyu36l3v7drg2"
        "v",
        false);
    ASSERT_TRUE(orchard_raw_bytes);
    constexpr OrchardAddrRawPart expected_raw_bytes = {
        0x3b, 0x68, 0xc2, 0x9b, 0x4a, 0x13, 0x8b, 0x28, 0x9f, 0xea, 0x8b,
        0x67, 0x95, 0xe6, 0x47, 0x59, 0xa7, 0xcd, 0x7c, 0x0a, 0xaf, 0x4b,
        0xb9, 0x8e, 0xd3, 0x07, 0x99, 0x59, 0xb0, 0xbb, 0xa9, 0xb7, 0x61,
        0x70, 0x4b, 0x6c, 0xfc, 0x14, 0x65, 0xad, 0x74, 0xbb, 0x05};
    EXPECT_EQ(orchard_raw_bytes.value(), expected_raw_bytes);
  }

  // Wrong
  {
    auto orchard_raw_bytes = GetOrchardRawBytes("u11", false);
    EXPECT_FALSE(orchard_raw_bytes.has_value());
  }
}

TEST(ZCashUtilsUnitTest, GetTransparentRawBytes) {
  // https://github.com/zcash/librustzcash/blob/zcash_address-0.3.1/components/zcash_address/src/kind/unified/address/test_vectors.rs#L472
  {
    auto transparent_raw_bytes = GetTransparentRawBytes(
        "u1n9znrl4zyuvds24rcapzglzapqdlax4r8rgkvek0y0xlzfjfvn7zexelrafkchea24w0"
        "30cr9jqsel7t8lvveaq7m7w4z0khmrlzc6748w9ldlccy02scd5xngtcv2yy4ctnyu9zn5"
        "m",
        false);
    EXPECT_EQ(std::vector<uint8_t>({0x65, 0x70, 0x4e, 0x3a, 0xb7, 0x67, 0xca,
                                    0x57, 0x8e, 0x5b, 0x09, 0x2f, 0xb4, 0x76,
                                    0x04, 0xf6, 0x59, 0x47, 0x5b, 0xae}),
              transparent_raw_bytes);
  }

  // Wrong
  {
    auto transparent_raw_bytes = GetTransparentRawBytes("u11", false);
    EXPECT_FALSE(transparent_raw_bytes.has_value());
  }
}

TEST(ZCashUtilsUnitTest, UnifiedAddressWithUnsupportedReceiverType) {
  const auto receivers =
      ParseZCashUnifiedAddress(kUnifiedAddressWithUnsupportedReceiver, false);
  ASSERT_FALSE(receivers.has_value());
  EXPECT_EQ(receivers.error(),
            mojom::ZCashAddressError::kInvalidUnifiedAddress);
  EXPECT_FALSE(
      GetOrchardRawBytes(kUnifiedAddressWithUnsupportedReceiver, false));
  EXPECT_FALSE(
      GetTransparentRawBytes(kUnifiedAddressWithUnsupportedReceiver, false));

  // An unknown typecode is a malformed address, so it is reported before a
  // network mismatch.
  const auto testnet_receivers =
      ParseZCashUnifiedAddress(kUnifiedAddressWithUnsupportedReceiver, true);
  ASSERT_FALSE(testnet_receivers.has_value());
  EXPECT_EQ(testnet_receivers.error(),
            mojom::ZCashAddressError::kInvalidUnifiedAddress);
}

TEST(ZCashUtilsUnitTest, RejectNonCanonicalUnsupportedUnifiedReceivers) {
  ParsedAddress orchard{ZCashAddrType::kOrchard, {}};
  ASSERT_TRUE(base::HexStringToBytes(kShieldedReceiverVectors[0].orchard,
                                     &orchard.second));
  const ParsedAddress unsupported{static_cast<ZCashAddrType>(253), {}};

  // An unknown typecode is rejected when it is read, including when the
  // receiver list is also misordered or duplicated.
  const std::vector<ParsedAddress> cases[] = {
      {unsupported, orchard}, {orchard, unsupported, unsupported}};
  for (const auto& parts : cases) {
    const auto address = GetMergedUnifiedAddress(parts, false);
    ASSERT_TRUE(address);
    const auto result = ParseZCashUnifiedAddress(*address, false);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), mojom::ZCashAddressError::kInvalidUnifiedAddress);
  }
}

TEST(ZCashUtilsUnitTest, ModifiedUnifiedAddresses) {
  auto valid = ParseZCashUnifiedAddress(kValidSaplingUnifiedAddress, false);
  ASSERT_TRUE(valid.has_value());
  ASSERT_EQ(valid->size(), 3u);
  EXPECT_EQ((*valid)[1].first, ZCashAddrType::kSapling);
  EXPECT_EQ(ExtractTransparentPart(kValidSaplingUnifiedAddress, false),
            kTransparentAddressOfModifiedUnifiedAddresses);
  EXPECT_TRUE(GetOrchardRawBytes(kValidSaplingUnifiedAddress, false));

  for (const char* address :
       {kOutOfOrderUnifiedAddress, kShortSaplingUnifiedAddress}) {
    SCOPED_TRACE(address);
    auto result = ParseZCashUnifiedAddress(address, false);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), mojom::ZCashAddressError::kInvalidUnifiedAddress);
    EXPECT_FALSE(ExtractTransparentPart(address, false));
    EXPECT_FALSE(GetOrchardRawBytes(address, false));
  }

  auto unknown =
      ParseZCashUnifiedAddress(kUnknownTypecodeUnifiedAddress, false);
  ASSERT_FALSE(unknown.has_value());
  EXPECT_EQ(unknown.error(), mojom::ZCashAddressError::kInvalidUnifiedAddress);
  EXPECT_FALSE(ExtractTransparentPart(kUnknownTypecodeUnifiedAddress, false));
}

TEST(ZCashUtilsUnitTest, GetTransparentReceiverAddress) {
  constexpr char kTransparentAddress[] = "t1dYrsWYsYMMMfm85AkRcvpPw8ieiTGCpab";
  auto decoded = DecodeZCashTransparentAddress(kTransparentAddress);
  ASSERT_TRUE(decoded);
  const std::vector<uint8_t> sapling(43);

  auto address = GetTransparentReceiverAddress(
      std::vector<ParsedAddress>{{ZCashAddrType::kP2PKH, decoded->pubkey_hash},
                                 {ZCashAddrType::kSapling, sapling}},
      false);
  ASSERT_TRUE(address.has_value());
  EXPECT_EQ(*address, kTransparentAddress);

  // P2SH receivers are not supported.
  address = GetTransparentReceiverAddress(
      std::vector<ParsedAddress>{{ZCashAddrType::kP2PSH, decoded->pubkey_hash},
                                 {ZCashAddrType::kSapling, sapling}},
      false);
  ASSERT_FALSE(address.has_value());
  EXPECT_EQ(address.error(), mojom::ZCashAddressError::kInvalidRecipientType);

  address = GetTransparentReceiverAddress(
      std::vector<ParsedAddress>{{ZCashAddrType::kSapling, sapling}}, false);
  ASSERT_FALSE(address.has_value());
  EXPECT_EQ(
      address.error(),
      mojom::ZCashAddressError::kInvalidUnifiedAddressMissingTransparentPart);

  address = GetTransparentReceiverAddress({}, false);
  ASSERT_FALSE(address.has_value());
  EXPECT_EQ(
      address.error(),
      mojom::ZCashAddressError::kInvalidUnifiedAddressMissingTransparentPart);
}

TEST(ZCashUtilsUnitTest, ValidateTransparentRecipientWithP2shReceiver) {
  std::vector<uint8_t> orchard;
  ASSERT_TRUE(
      base::HexStringToBytes(kShieldedReceiverVectors[0].orchard, &orchard));
  const auto unified_address = GetMergedUnifiedAddress(
      {{ZCashAddrType::kP2PSH, std::vector<uint8_t>(20)},
       {ZCashAddrType::kOrchard, orchard}},
      false);
  ASSERT_TRUE(unified_address);
  const auto result =
      ValidateTransparentRecipientAddress(false, *unified_address);
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error(), mojom::ZCashAddressError::kInvalidRecipientType);
}

TEST(ZCashUtilsUnitTest, OrchardAddress) {
  // All addresses are present
  // https://github.com/zcash/librustzcash/blob/zcash_address-0.3.1/components/zcash_address/src/kind/unified/address/test_vectors.rs#L84
  {
    std::string addr =
        "u1pg2aaph7jp8rpf6yhsza25722sg5fcn3vaca6ze27hqjw7jvvhhuxkpcg0ge9xh6drsg"
        "dk"
        "da8qjq5chpehkcpxf87rnjryjqwymdheptpvnljqqrjqzjwkc2ma6hcq666kgwfytxwac8"
        "ey"
        "ex6ndgr6ezte66706e3vaqrd25dzvzkc69kw0jgywtd0cmq52q5lkw6uh7hyvzjse8ksx";
    auto orchard_part = ExtractOrchardPart(addr, false);
    auto orchard_raw_bytes = OrchardAddrRawPart(
        {0xce, 0xcb, 0xe5, 0xe6, 0x89, 0xa4, 0x53, 0xa3, 0xfe, 0x10, 0xcc,
         0xf7, 0x61, 0x7e, 0x6c, 0x1f, 0xb3, 0x82, 0x81, 0x9d, 0x7f, 0xc9,
         0x20, 0x0a, 0x1f, 0x42, 0x09, 0x2a, 0xc8, 0x4a, 0x30, 0x37, 0x8f,
         0x8c, 0x1f, 0xb9, 0x0d, 0xff, 0x71, 0xa6, 0xd5, 0x04, 0x2d});
    auto transparent_raw_bytes = std::vector<uint8_t>(
        {0xca, 0xd2, 0x68, 0x75, 0x8c, 0x5e, 0x71, 0x49, 0x30, 0x66,
         0x44, 0x6b, 0x98, 0xe7, 0x1d, 0xf9, 0xd1, 0xd6, 0xa5, 0xca});
    EXPECT_EQ(GetOrchardRawBytes(addr, false), orchard_raw_bytes);
    EXPECT_EQ(GetTransparentRawBytes(addr, false), transparent_raw_bytes);
    ASSERT_TRUE(orchard_part.has_value());
    EXPECT_EQ(*orchard_part,
              GetOrchardUnifiedAddress(orchard_raw_bytes, false));
  }

  // Orchard only
  // https://github.com/zcash/librustzcash/blob/zcash_address-0.3.1/components/zcash_address/src/kind/unified/address/test_vectors.rs#L524
  {
    std::string addr =
        "u1ddnjsdcpm36r6aq79n3s68shjweksnmwtdltrh046s8m6xcws9ygyawalxx8n6hg6veg"
        "k0wh8zjnafxgh6msppjsljvyt0ynece3lvm0";
    auto orchard_part = ExtractOrchardPart(addr, false);
    auto orchard_raw_bytes = OrchardAddrRawPart(
        {0xe3, 0x40, 0x63, 0x65, 0x42, 0xec, 0xe1, 0xc8, 0x12, 0x85, 0xed,
         0x4e, 0xab, 0x44, 0x8a, 0xdb, 0xb5, 0xa8, 0xc0, 0xf4, 0xd3, 0x86,
         0xee, 0xff, 0x33, 0x7e, 0x88, 0xe6, 0x91, 0x5f, 0x6c, 0x3e, 0xc1,
         0xb6, 0xea, 0x83, 0x5a, 0x88, 0xd5, 0x66, 0x12, 0xd2, 0xbd});
    EXPECT_EQ(GetOrchardRawBytes(addr, false), orchard_raw_bytes);
    ASSERT_TRUE(orchard_part.has_value());
    EXPECT_EQ(*orchard_part,
              GetOrchardUnifiedAddress(orchard_raw_bytes, false));
    EXPECT_EQ(addr, *orchard_part);
  }

  // No orchard part
  // https://github.com/zcash/librustzcash/blob/zcash_address-0.3.1/components/zcash_address/src/kind/unified/address/test_vectors.rs#L454
  {
    std::string addr =
        "u1mtnedjgkz5ln6zzs7nrcyt8mertjundexqdxx52n2x4ww3v52s0akf3qy6sqlze3nexc"
        "jsxtcajglxcdwg47dsrrva6g5t4nf8u3sjchhkmsqghelysrn0cl52c2m8uuv3nyfdv258"
        "jjqnvd4lgqtugc8aqvpmt05c49qv2yqlhxvnq9phdamm4xv89cc7tzvzgmwltxxdsvme44"
        "dgzt8prkcwcsma8cdr76m8n0xwj02tpr9086a237xakkdf8fumsj8u4r6qlf0d59x0mw83"
        "ar36vrcr94zsherapa0566vd22";
    auto orchard_part = ExtractOrchardPart(addr, false);
    EXPECT_FALSE(orchard_part.has_value());
  }

  // Wrong address
  {
    std::string addr =
        "u1ddnjsdcpm36r6aq79n3s68shjweksnmwtdltrh046s8m6xcws9ygyawalxx8n6hg6veg"
        "k0wh8zjnafxgh6msppjsljvyt0ynece3lvm0mm";
    auto orchard_part = ExtractOrchardPart(addr, false);
    EXPECT_FALSE(orchard_part.has_value());
  }
}

TEST(ZCashUtilsUnitTest, GetMergedUnifiedAddress) {
  // https://github.com/zcash/librustzcash/blob/zcash_address-0.3.1/components/zcash_address/src/kind/unified/address/test_vectors.rs#L472
  {
    auto addr = GetMergedUnifiedAddress(
        {ParsedAddress(
             ZCashAddrType::kP2PKH,
             std::vector<uint8_t>({0x65, 0x70, 0x4e, 0x3a, 0xb7, 0x67, 0xca,
                                   0x57, 0x8e, 0x5b, 0x09, 0x2f, 0xb4, 0x76,
                                   0x04, 0xf6, 0x59, 0x47, 0x5b, 0xae})),
         ParsedAddress(
             ZCashAddrType::kOrchard,
             std::vector<uint8_t>(
                 {0x5f, 0x09, 0xa9, 0x80, 0x7a, 0x56, 0x32, 0x3b, 0x26,
                  0x3b, 0x05, 0xdf, 0x36, 0x8d, 0xc2, 0x83, 0x91, 0xb2,
                  0x1a, 0x64, 0xa0, 0xe1, 0xb4, 0x0f, 0x9a, 0x68, 0x03,
                  0xb7, 0xe6, 0x8f, 0x39, 0x05, 0x92, 0x3f, 0x35, 0xcb,
                  0x01, 0xf1, 0x19, 0xb2, 0x23, 0xf4, 0x93}))},
        false);
    EXPECT_EQ(addr,
              "u1n9znrl4zyuvds24rcapzglzapqdlax4r8rgkvek0y0xlzfjfvn7zexe"
              "lrafkchea24w030cr9jqsel7t8lvveaq7m7w4z0khmrlzc6748w9ldlcc"
              "y02scd5xngtcv2yy4ctnyu9zn5m");
  }

  // https://github.com/zcash/librustzcash/blob/zcash_address-0.3.1/components/zcash_address/src/kind/unified/address/test_vectors.rs#L540
  {
    auto addr = GetMergedUnifiedAddress(
        {ParsedAddress(
            ZCashAddrType::kOrchard,
            std::vector<uint8_t>(
                {0x3f, 0xad, 0xf8, 0xed, 0xb2, 0x0a, 0x33, 0x01, 0xe8,
                 0x26, 0x0a, 0xa3, 0x11, 0xf4, 0xcb, 0xd5, 0x4d, 0x7d,
                 0x6a, 0x76, 0xba, 0xac, 0x88, 0xc2, 0x44, 0xb0, 0xb1,
                 0x21, 0xc6, 0xdc, 0x22, 0xa8, 0xbc, 0xce, 0x15, 0x89,
                 0x8e, 0x26, 0x78, 0x29, 0xfc, 0x1e, 0x01}))},
        false);
    EXPECT_EQ(addr,
              "u1nztelxna9h7w0vtpd2xjhxt4lpu8s9cmdl8n8vcr7actf2ny45nd07cy8cyuhu"
              "vw3axcp545y0ktq9cezuzx84jyhex8dk4tdvwhu4dl");
  }
}

TEST(ZCashUtilsUnitTest, OutputZCashTransparentAddressSupported) {
  EXPECT_FALSE(OutputZCashTransparentAddressSupported(
      "t1Hsc1LR8yKnbbe3twRp88p6vFfC5t7DLbs__", false));
  EXPECT_TRUE(OutputZCashTransparentAddressSupported(
      "t1Hsc1LR8yKnbbe3twRp88p6vFfC5t7DLbs", false));
  EXPECT_FALSE(OutputZCashTransparentAddressSupported(
      "t1Hsc1LR8yKnbbe3twRp88p6vFfC5t7DLbs", true));
  EXPECT_TRUE(OutputZCashTransparentAddressSupported(
      "tm9iMLAuYMzJ6jtFLcA7rzUmfreGuKvr7Ma", true));
  EXPECT_FALSE(OutputZCashTransparentAddressSupported(
      "tm9iMLAuYMzJ6jtFLcA7rzUmfreGuKvr7Ma", false));
}

TEST(ZCashUtilsUnitTest, RevertHex) {
  EXPECT_FALSE(RevertHex("0x"));
  EXPECT_FALSE(RevertHex("0xYY"));
  EXPECT_FALSE(RevertHex("0xa"));
  EXPECT_FALSE(RevertHex(""));
  EXPECT_EQ(
      RevertHex(
          "000000000061ef6a26dcf7597a3ffddd087c23df5f44398d070dbd26a9699ae9"),
      "0xe99a69a926bd0d078d39445fdf237c08ddfd3f7a59f7dc266aef610000000000");
  EXPECT_EQ(
      RevertHex(
          "000000000049900203ce1cba81a36d29390ea40fc78cf4799e8139b96f3a8114"),
      "0x14813a6fb939819e79f48cc70fa40e39296da381ba1cce030290490000000000");
}

TEST(ZCashUtilsUnitTest, OrchardMemo) {
  EXPECT_FALSE(ToOrchardMemo(std::nullopt));
  EXPECT_FALSE(OrchardMemoToVec(std::nullopt));
  {
    OrchardMemo memo;
    memo.fill(1);
    EXPECT_EQ(OrchardMemoToVec(memo),
              std::vector<uint8_t>(kOrchardMemoSize, 1));
  }

  {
    OrchardMemo memo;
    memo.fill(2);
    EXPECT_EQ(memo, ToOrchardMemo(std::vector<uint8_t>(kOrchardMemoSize, 2)));
  }

  {
    OrchardMemo memo;
    memo.fill(1);
    memo.back() = 0;
    EXPECT_EQ(memo,
              ToOrchardMemo(std::vector<uint8_t>(kOrchardMemoSize - 1, 1)));
  }
  EXPECT_FALSE(ToOrchardMemo(std::vector<uint8_t>(kOrchardMemoSize + 1, 1)));
}

TEST(ZCashUtilsUnitTest, ZCashAddressToScriptPubkey_Fails) {
  // Chain mismatch.
  {
    EXPECT_FALSE(ZCashAddressToScriptPubkey(
        "tmCxJG72RWN66xwPtNgu4iKHpyysGrc7rEg", false));
    EXPECT_FALSE(ZCashAddressToScriptPubkey(
        "t1Hsc1LR8yKnbbe3twRp88p6vFfC5t7DLbs", true));
  }

  // Can't decode address.
  {
    EXPECT_FALSE(ZCashAddressToScriptPubkey(
        "tmCxJG72RWN66xwPtNgu4iKHpyysGrc7rE0", true));
    EXPECT_FALSE(ZCashAddressToScriptPubkey(
        "t1Hsc1LR8yKnbbe3twRp88p6vFfC5t7DLb0", false));
  }
}

TEST(ZCashUtilsUnitTest, ZCashAddressToScriptPubkey) {
  auto testnet_script =
      ZCashAddressToScriptPubkey("tmCxJG72RWN66xwPtNgu4iKHpyysGrc7rEg", true);
  ASSERT_TRUE(testnet_script.has_value());
  EXPECT_EQ("0x76a914238ba3549d04a616913940e04d30fa5494f3bffc88ac",
            ToHex(*testnet_script));
  auto mainnet_script =
      ZCashAddressToScriptPubkey("t1Hsc1LR8yKnbbe3twRp88p6vFfC5t7DLbs", false);
  ASSERT_TRUE(mainnet_script.has_value());
  EXPECT_EQ("0x76a914000000000000000000000000000000000000000088ac",
            ToHex(*mainnet_script));
}

TEST(ZCashUtilsUnitTest, GetNu8ActivationHeight) {
  EXPECT_EQ(GetNu8ActivationHeight(mojom::kZCashMainnet), 3685000u);
  EXPECT_EQ(GetNu8ActivationHeight(mojom::kZCashTestnet), 4726000u);

  // Unknown chain IDs must not fall back to mainnet.
  EXPECT_EQ(GetNu8ActivationHeight(""), std::nullopt);
  EXPECT_EQ(GetNu8ActivationHeight("zcashregtest"), std::nullopt);
  EXPECT_EQ(GetNu8ActivationHeight("mainnet"), std::nullopt);
}

}  // namespace brave_wallet
