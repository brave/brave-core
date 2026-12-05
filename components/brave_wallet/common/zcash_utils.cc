/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/common/zcash_utils.h"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/check_op.h"
#include "base/containers/extend.h"
#include "base/containers/span.h"
#include "base/containers/span_reader.h"
#include "base/containers/span_rust.h"
#include "base/containers/to_vector.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "brave/components/brave_wallet/common/bech32.h"
#include "brave/components/brave_wallet/common/btc_like_serializer_stream.h"
#include "brave/components/brave_wallet/common/encoding_utils.h"
#include "brave/components/brave_wallet/common/f4_jumble.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/hash_utils.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "brave/components/brave_wallet/common/lib.rs.h"
#include "brave/components/brave_wallet/common/value_conversion_utils.h"
#include "brave/third_party/bitcoin-core/src/src/base58.h"

namespace brave_wallet {

namespace {
constexpr char kTestnetHRP[] = "utest";
constexpr char kMainnetHRP[] = "u";
constexpr size_t kPaddedHrpSize = 16u;
constexpr size_t kPubKeyHashSize = 20u;
constexpr size_t kPrefixSize = 2u;
constexpr size_t kSaplingDiversifierSize = 11u;
constexpr size_t kSaplingReceiverSize = 43u;
constexpr uint32_t kMaxCompactSize = 0x02000000;
constexpr size_t kMaxKnownReceiverSize =
    std::max(kOrchardRawBytesSize, kSaplingReceiverSize);

std::array<uint8_t, kPaddedHrpSize> GetPaddedHRP(std::string_view hrp) {
  CHECK_LE(hrp.size(), kPaddedHrpSize);
  std::array<uint8_t, kPaddedHrpSize> padded_hrp = {};
  std::ranges::copy(base::as_byte_span(hrp), padded_hrp.begin());
  return padded_hrp;
}

bool IsValidUnifiedReceiver(const ParsedAddress& receiver) {
  const auto& [type, bytes] = receiver;
  switch (type) {
    case ZCashAddrType::kP2PKH:
    case ZCashAddrType::kP2PSH:
      return bytes.size() == kPubKeyHashSize;
    case ZCashAddrType::kSapling:
      return features::kZCashSaplingReceiverValidationEnabled.Get()
                 ? ValidateSaplingReceiver(bytes)
                 : bytes.size() == kSaplingReceiverSize;
    case ZCashAddrType::kOrchard:
      return ValidateOrchardReceiver(bytes);
  }
  return false;
}

std::vector<uint8_t> SerializeUnifiedAddress(
    const std::vector<ParsedAddress>& parts) {
  BtcLikeSerializerStream stream;
  for (const auto& part : parts) {
    stream.PushCompactSize(part.first);
    stream.PushSizeAndBytes(part.second);
  }
  return std::move(stream).Take();
}

// ZIP-316 uses canonical CompactSize values for both typecodes and lengths.
std::optional<uint32_t> ReadUnifiedAddressCompactSize(
    base::SpanReader<const uint8_t>& reader) {
  auto prefix = reader.ReadU8LittleEndian();
  if (!prefix) {
    return std::nullopt;
  }
  if (*prefix < 253) {
    return *prefix;
  }
  if (*prefix == 253) {
    auto value = reader.ReadU16LittleEndian();
    if (value && *value >= 253) {
      return *value;
    }
  } else if (*prefix == 254) {
    auto value = reader.ReadU32LittleEndian();
    if (value && *value > 0xffff && *value <= kMaxCompactSize) {
      return value;
    }
  }
  // Canonical 0xff values exceed the CompactSize limit.
  return std::nullopt;
}

base::expected<std::vector<ParsedAddress>, mojom::ZCashAddressError>
ParseUnifiedAddressBody(base::span<const uint8_t> dejumbled_data) {
  using AddressError = mojom::ZCashAddressError;
  const auto malformed =
      base::unexpected(AddressError::kInvalidUnifiedAddress);
  base::SpanReader<const uint8_t> reader(dejumbled_data);
  std::optional<uint32_t> previous_typecode;
  bool has_unsupported_receiver = false;
  std::vector<ParsedAddress> result;
  while (reader.remaining() != 0) {
    auto typecode = ReadUnifiedAddressCompactSize(reader);
    auto size = ReadUnifiedAddressCompactSize(reader);
    if (!typecode || !size) {
      return malformed;
    }
    auto receiver = reader.Read(*size);
    if (!receiver) {
      return malformed;
    }
    // ZIP-316 requires strictly ascending numerical order for all typecodes,
    // including unknown ones. Equal typecodes are duplicates.
    if (previous_typecode && *typecode <= *previous_typecode) {
      return malformed;
    }
    previous_typecode = typecode;

    // Deliberately stricter than ZIP-316, which says to ignore unknown
    // typecodes: the wallet refuses addresses it cannot fully interpret.
    if (*typecode > ZCashAddrType::kMaxValue) {
      has_unsupported_receiver = true;
      continue;
    }
    if (*size > kMaxKnownReceiverSize) {
      return malformed;
    }
    result.emplace_back(static_cast<ZCashAddrType>(*typecode),
                        base::ToVector(*receiver));
  }

  // In canonical order the transparent typecodes, if present, come first.
  if (!previous_typecode || *previous_typecode < ZCashAddrType::kSapling ||
      (result.size() >= 2 && result[0].first == ZCashAddrType::kP2PKH &&
       result[1].first == ZCashAddrType::kP2PSH) ||
      !std::ranges::all_of(result, IsValidUnifiedReceiver)) {
    return malformed;
  }
  if (has_unsupported_receiver) {
    return base::unexpected(AddressError::kInvalidRecipientType);
  }
  // Callers rely on front()/back() being valid.
  CHECK(!result.empty());
  return result;
}

std::vector<uint8_t> GetNetworkPrefix(bool is_testnet) {
  return is_testnet ? std::vector<uint8_t>({0x1d, 0x25})
                    : std::vector<uint8_t>({0x1c, 0xb8});
}

}  // namespace

bool ValidateOrchardReceiver(base::span<const uint8_t> receiver) {
  return receiver.size() == kOrchardRawBytesSize &&
         validate_orchard_receiver(base::SpanToRustSlice(receiver));
}

bool ValidateSaplingReceiver(base::span<const uint8_t> receiver) {
  if (receiver.size() != kSaplingReceiverSize) {
    return false;
  }

  // https://zips.z.cash/protocol/protocol.pdf#concretegrouphashjubjub
  constexpr char kGroupHashFirstBlock[] =
      "096b36a5804bfacef1691e173c366a47ff5ba84a44f26ddd7e8d9f79d5b42df0";
  constexpr char kPersonalizer[] = "Zcash_gd";
  auto [diversifier, key] =
      receiver.first<kSaplingReceiverSize>().split_at<kSaplingDiversifierSize>();
  const auto first_block = base::byte_span_from_cstring(kGroupHashFirstBlock);
  constexpr size_t kFirstBlockSize = decltype(first_block)::extent;
  std::array<uint8_t, kFirstBlockSize + kSaplingDiversifierSize> input;
  auto [prefix, diversifier_bytes] = base::span(input).split_at<kFirstBlockSize>();
  prefix.copy_from(first_block);
  diversifier_bytes.copy_from(diversifier);
  const auto digest =
      Blake2s256Hash(input, base::byte_span_from_cstring(kPersonalizer));
  return validate_sapling_receiver(base::SpanToRustSlice(base::span(digest)),
                                   base::SpanToRustSlice(key));
}

base::DictValue OrchardNote::ToValue() const {
  base::DictValue dict;

  dict.Set("addr", base::HexEncode(addr));
  dict.Set("block_id", base::NumberToString(block_id));
  dict.Set("nullifier", base::HexEncode(nullifier));
  dict.Set("amount", base::NumberToString(amount));
  dict.Set("orchard_commitment_tree_position",
           base::NumberToString(orchard_commitment_tree_position));
  dict.Set("rho", base::HexEncode(rho));
  dict.Set("seed", base::HexEncode(seed));
  dict.Set("note_version", base::NumberToString(note_version));

  return dict;
}

base::expected<void, mojom::ZCashAddressError>
ValidateTransparentRecipientAddress(bool testnet, const std::string& addr) {
  if (IsUnifiedAddress(addr)) {
    auto parts = ParseZCashUnifiedAddress(addr, testnet);
    if (!parts.has_value()) {
      return base::unexpected(parts.error());
    }
    auto transparent = GetTransparentReceiverAddress(*parts, testnet);
    if (!transparent.has_value()) {
      return base::unexpected(transparent.error());
    }
    return base::ok();
  }

  auto decoded = DecodeZCashTransparentAddress(addr);
  if (!decoded) {
    return base::unexpected(
        mojom::ZCashAddressError::kInvalidTransparentAddress);
  }

  if (decoded->testnet != testnet) {
    return base::unexpected(
        mojom::ZCashAddressError::kInvalidAddressNetworkMismatch);
  }

  return base::ok();
}

base::expected<void, mojom::ZCashAddressError> ValidateOrchardRecipientAddress(
    bool testnet,
    const std::string& addr) {
  if (!IsUnifiedAddress(addr)) {
    return base::unexpected(mojom::ZCashAddressError::kInvalidUnifiedAddress);
  }

  auto parts = ParseZCashUnifiedAddress(addr, testnet);
  if (!parts.has_value()) {
    return base::unexpected(parts.error());
  }

  if (parts->back().first != ZCashAddrType::kOrchard) {
    return base::unexpected(
        mojom::ZCashAddressError::kInvalidUnifiedAddressMissingOrchardPart);
  }

  return base::ok();
}

// static
std::optional<OrchardNote> OrchardNote::FromValue(
    const base::DictValue& value) {
  OrchardNote result;
  if (!ReadHexByteArrayTo<kOrchardRawBytesSize>(value, "addr", result.addr)) {
    return std::nullopt;
  }

  if (!ReadUint32StringTo(value, "block_id", result.block_id)) {
    return std::nullopt;
  }

  if (!ReadHexByteArrayTo<kOrchardNullifierSize>(value, "nullifier",
                                                 result.nullifier)) {
    return std::nullopt;
  }

  if (!ReadUint64StringTo(value, "amount", result.amount)) {
    return std::nullopt;
  }

  if (!ReadUint32StringTo(value, "orchard_commitment_tree_position",
                          result.orchard_commitment_tree_position)) {
    return std::nullopt;
  }

  if (!ReadHexByteArrayTo<kOrchardNoteRhoSize>(value, "rho", result.rho)) {
    return std::nullopt;
  }

  if (!ReadHexByteArrayTo<kOrchardNoteRSeedSize>(value, "seed", result.seed)) {
    return std::nullopt;
  }

  // Older serialized notes omit note_version; treat them as Orchard (v2).
  if (!value.Find("note_version")) {
    result.note_version = 2;
  } else if (!ReadUint32StringTo(value, "note_version", result.note_version)) {
    return std::nullopt;
  }

  return result;
}

base::DictValue OrchardInput::ToValue() const {
  base::DictValue dict;

  // Do not serialize witness ATM since it is calculated before post
  dict.Set("note", note.ToValue());

  return dict;
}

// static
std::optional<OrchardInput> OrchardInput::FromValue(
    const base::DictValue& value) {
  OrchardInput result;

  auto* note_dict = value.FindDict("note");
  if (!note_dict) {
    return std::nullopt;
  }
  auto note = OrchardNote::FromValue(*note_dict);
  if (!note) {
    return std::nullopt;
  }

  result.note = *note;

  return result;
}

OrchardNoteWitness::OrchardNoteWitness() = default;
OrchardNoteWitness::~OrchardNoteWitness() = default;
OrchardNoteWitness::OrchardNoteWitness(const OrchardNoteWitness& other) =
    default;

OrchardInput::OrchardInput() = default;
OrchardInput::~OrchardInput() = default;
OrchardInput::OrchardInput(const OrchardInput& other) = default;

OrchardSpendsBundle::OrchardSpendsBundle() = default;
OrchardSpendsBundle::~OrchardSpendsBundle() = default;
OrchardSpendsBundle::OrchardSpendsBundle(const OrchardSpendsBundle& other) =
    default;

DecodedZCashTransparentAddress::DecodedZCashTransparentAddress() = default;
DecodedZCashTransparentAddress::~DecodedZCashTransparentAddress() = default;
DecodedZCashTransparentAddress::DecodedZCashTransparentAddress(
    const DecodedZCashTransparentAddress& other) = default;
DecodedZCashTransparentAddress& DecodedZCashTransparentAddress::operator=(
    const DecodedZCashTransparentAddress& other) = default;
DecodedZCashTransparentAddress::DecodedZCashTransparentAddress(
    DecodedZCashTransparentAddress&& other) = default;
DecodedZCashTransparentAddress& DecodedZCashTransparentAddress::operator=(
    DecodedZCashTransparentAddress&& other) = default;

base::DictValue OrchardOutput::ToValue() const {
  base::DictValue dict;

  dict.Set("address", base::HexEncode(addr));
  dict.Set("amount", base::NumberToString(value));
  if (memo) {
    dict.Set("memo", base::HexEncode(memo.value()));
  }

  return dict;
}

// static
std::optional<OrchardOutput> OrchardOutput::FromValue(
    const base::DictValue& value) {
  OrchardOutput result;
  if (!ReadHexByteArrayTo<kOrchardRawBytesSize>(value, "address",
                                                result.addr)) {
    return std::nullopt;
  }

  if (!ReadUint64StringTo(value, "amount", result.value)) {
    return std::nullopt;
  }

  if (value.contains("memo")) {
    auto memo = OrchardMemo();
    if (!ReadHexByteArrayTo<kOrchardMemoSize>(value, "memo", memo)) {
      return std::nullopt;
    }
    result.memo = memo;
  }

  return result;
}

bool OutputZCashTransparentAddressSupported(const std::string& address,
                                            bool is_testnet) {
  auto decoded_address = DecodeZCashTransparentAddress(address);
  if (!decoded_address) {
    return false;
  }
  if (decoded_address->testnet != is_testnet) {
    return false;
  }

  return true;
}

bool IsUnifiedAddress(std::string_view address) {
  return base::StartsWith(address, "u1", base::CompareCase::INSENSITIVE_ASCII) ||
         base::StartsWith(address, "utest1",
                          base::CompareCase::INSENSITIVE_ASCII);
}

std::string PubkeyToTransparentAddress(base::span<const uint8_t> pubkey,
                                       bool testnet) {
  std::vector<uint8_t> result = GetNetworkPrefix(testnet);

  base::Extend(result, Hash160(pubkey));

  return Base58EncodeWithCheck(result);
}

std::optional<std::string> PubkeyHashToTransparentAddress(
    base::span<const uint8_t> pubkey_hash,
    bool testnet) {
  // Hash160 output size is 20 bytes
  if (pubkey_hash.size() != 20u) {
    return std::nullopt;
  }
  std::vector<uint8_t> result = GetNetworkPrefix(testnet);
  result.insert(result.end(), pubkey_hash.begin(), pubkey_hash.end());
  return Base58EncodeWithCheck(result);
}

std::optional<DecodedZCashTransparentAddress> DecodeZCashTransparentAddress(
    const std::string& address) {
  std::vector<uint8_t> decode_result;
  if (!DecodeBase58Check(address, decode_result,
                         kPubKeyHashSize + kPrefixSize)) {
    return std::nullopt;
  }

  bool is_testnet = decode_result[0] == 0x1d && decode_result[1] == 0x25;
  bool is_mainnet = decode_result[0] == 0x1c && decode_result[1] == 0xb8;

  if (!is_testnet && !is_mainnet) {
    return std::nullopt;
  }

  std::vector<uint8_t> body(decode_result.begin() + kPrefixSize,
                            decode_result.end());

  DecodedZCashTransparentAddress result;
  result.pubkey_hash = body;
  result.testnet = is_testnet;

  return result;
}

std::optional<std::vector<uint8_t>> ZCashAddressToScriptPubkey(
    const std::string& address,
    bool is_testnet) {
  auto decoded_address = DecodeZCashTransparentAddress(address);
  if (!decoded_address) {
    return std::nullopt;
  }

  if (is_testnet != decoded_address->testnet) {
    return std::nullopt;
  }

  BtcLikeSerializerStream stream;
  CHECK_EQ(decoded_address->pubkey_hash.size(), 20u);

  stream.Push8(uint8_t{0x76u});                    // OP_DUP
  stream.Push8(uint8_t{0xa9u});                    // OP_HASH
  stream.Push8(uint8_t{0x14u});                    // hash size
  stream.PushBytes(decoded_address->pubkey_hash);  // hash
  stream.Push8(uint8_t{0x88u});                    // OP_EQUALVERIFY
  stream.Push8(uint8_t{0xacu});                    // OP_CHECKSIG

  return std::move(stream).Take();
}

base::expected<std::vector<ParsedAddress>, mojom::ZCashAddressError>
ParseZCashUnifiedAddress(std::string_view unified_address, bool is_testnet) {
  const auto malformed =
      base::unexpected(mojom::ZCashAddressError::kInvalidUnifiedAddress);
  auto bech_result = bech32::Decode(unified_address);
  if (!bech_result || bech_result->encoding != bech32::Encoding::kBech32m) {
    return malformed;
  }

  const std::string& hrp = bech_result->hrp;
  if (hrp != kMainnetHRP && hrp != kTestnetHRP) {
    return malformed;
  }

  auto reverted = RevertF4Jumble(bech_result->data);
  if (!reverted || reverted->size() < kPaddedHrpSize) {
    return malformed;
  }

  auto [body, padded_hrp] =
      base::span(*reverted).split_at(reverted->size() - kPaddedHrpSize);

  if (GetPaddedHRP(hrp) != padded_hrp) {
    return malformed;
  }

  auto parts = ParseUnifiedAddressBody(body);
  // Malformed addresses are reported first; a network mismatch takes
  // precedence over an unsupported receiver type.
  if (!parts.has_value() &&
      parts.error() != mojom::ZCashAddressError::kInvalidRecipientType) {
    return base::unexpected(parts.error());
  }
  if ((hrp == kTestnetHRP) != is_testnet) {
    return base::unexpected(
        mojom::ZCashAddressError::kInvalidAddressNetworkMismatch);
  }
  return parts;
}

base::expected<std::string, mojom::ZCashAddressError>
GetTransparentReceiverAddress(base::span<const ParsedAddress> receivers,
                              bool is_testnet) {
  if (!receivers.empty() && receivers.front().first == ZCashAddrType::kP2PSH) {
    return base::unexpected(mojom::ZCashAddressError::kInvalidRecipientType);
  }
  // Typecodes are sorted, so a P2PKH receiver can only be the first one.
  if (receivers.empty() || receivers.front().first != ZCashAddrType::kP2PKH) {
    return base::unexpected(
        mojom::ZCashAddressError::kInvalidUnifiedAddressMissingTransparentPart);
  }
  auto address =
      PubkeyHashToTransparentAddress(receivers.front().second, is_testnet);
  if (!address) {
    return base::unexpected(mojom::ZCashAddressError::kInvalidUnifiedAddress);
  }
  return std::move(*address);
}

// https://zips.z.cash/zip-0316#encoding-of-unified-addresses
std::optional<std::string> ExtractTransparentPart(
    const std::string& unified_address,
    bool is_testnet) {
  auto parts = ParseZCashUnifiedAddress(unified_address, is_testnet);
  if (!parts.has_value()) {
    return std::nullopt;
  }
  auto address = GetTransparentReceiverAddress(*parts, is_testnet);
  if (!address.has_value()) {
    return std::nullopt;
  }
  return std::move(*address);
}

std::optional<OrchardAddrRawPart> GetOrchardRawBytes(
    const std::string& unified_address,
    bool is_testnet) {
  auto parts = ParseZCashUnifiedAddress(unified_address, is_testnet);
  if (!parts.has_value() || parts->back().first != ZCashAddrType::kOrchard) {
    return std::nullopt;
  }
  OrchardAddrRawPart result;
  base::span(result).copy_from(parts->back().second);
  return result;
}

std::optional<std::vector<uint8_t>> GetTransparentRawBytes(
    const std::string& unified_address,
    bool is_testnet) {
  auto parts = ParseZCashUnifiedAddress(unified_address, is_testnet);
  if (!parts.has_value() || parts->front().first != ZCashAddrType::kP2PKH) {
    return std::nullopt;
  }
  return std::move(parts->front().second);
}

std::optional<std::string> ExtractOrchardPart(
    const std::string& unified_address,
    bool is_testnet) {
  auto bytes = GetOrchardRawBytes(unified_address, is_testnet);
  if (!bytes) {
    return std::nullopt;
  }
  return GetOrchardUnifiedAddress(bytes.value(), is_testnet);
}

std::optional<std::string> RevertHex(const std::string& hex) {
  if (hex.empty()) {
    return std::nullopt;
  }
  std::vector<uint8_t> bytes;
  if (!PrefixedHexStringToBytes("0x" + hex, &bytes)) {
    return std::nullopt;
  }
  std::reverse(bytes.begin(), bytes.end());
  return ToHex(bytes);
}

std::optional<std::string> GetMergedUnifiedAddress(
    const std::vector<ParsedAddress>& parts,
    bool is_testnet) {
  if (parts.empty()) {
    return std::nullopt;
  }
  std::string_view hrp = is_testnet ? kTestnetHRP : kMainnetHRP;

  auto bytes = SerializeUnifiedAddress(parts);
  base::Extend(bytes, GetPaddedHRP(hrp));

  auto jumbled = ApplyF4Jumble(bytes);
  if (!jumbled) {
    return std::nullopt;
  }

  auto encoded = bech32::Encode(*jumbled, hrp, bech32::Encoding::kBech32m);
  if (encoded.empty()) {
    return std::nullopt;
  }
  return encoded;
}

std::optional<std::string> GetOrchardUnifiedAddress(
    base::span<const uint8_t> orchard_part,
    bool testnet) {
  return GetMergedUnifiedAddress(
      {ParsedAddress(
          ZCashAddrType::kOrchard,
          std::vector<uint8_t>(orchard_part.begin(), orchard_part.end()))},
      testnet);
}

std::optional<OrchardMemo> ToOrchardMemo(
    const std::optional<std::vector<uint8_t>>& input) {
  if (!input) {
    return std::nullopt;
  }

  if (input->size() > kOrchardMemoSize) {
    return std::nullopt;
  }

  std::array<uint8_t, kOrchardMemoSize> output = {};
  std::ranges::copy(*input, output.begin());
  return output;
}

std::optional<std::vector<uint8_t>> OrchardMemoToVec(
    const std::optional<OrchardMemo>& memo) {
  if (!memo) {
    return std::nullopt;
  }

  return std::vector<uint8_t>{memo->begin(), memo->end()};
}

}  // namespace brave_wallet
