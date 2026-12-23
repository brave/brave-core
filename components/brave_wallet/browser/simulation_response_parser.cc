/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/simulation_response_parser.h"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "base/numerics/checked_math.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "brave/components/brave_wallet/browser/eth_abi_decoder.h"
#include "brave/components/brave_wallet/browser/simulation_responses.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/eth_abi_utils.h"
#include "brave/components/brave_wallet/common/eth_address.h"
#include "brave/components/brave_wallet/common/hex_utils.h"

namespace brave_wallet {

namespace {

mojom::BlowfishWarningSeverity ParseWarningSeverity(
    const simulation_responses::WarningSeverity& severity) {
  switch (severity) {
    case simulation_responses::WarningSeverity::kCritical:
      return mojom::BlowfishWarningSeverity::kCritical;

    case simulation_responses::WarningSeverity::kWarning:
      return mojom::BlowfishWarningSeverity::kWarning;

    default:
      return mojom::BlowfishWarningSeverity::kWarning;
  }
}

mojom::BlowfishWarningKind ParseWarningKind(const std::string& kind) {
  if (kind == "APPROVAL_TO_EOA") {
    return mojom::BlowfishWarningKind::kApprovalToEOA;
  } else if (kind == "BLOCKLISTED_DOMAIN_CROSS_ORIGIN") {
    return mojom::BlowfishWarningKind::kBlocklistedDomainCrossOrigin;
  } else if (kind == "BLUR_BULK_ORDER_NOT_ON_BLUR") {
    return mojom::BlowfishWarningKind::kBlurBulkOrderNotOnBlur;
  } else if (kind == "BLUR_V2_ORDER_NOT_ON_BLUR") {
    return mojom::BlowfishWarningKind::kBlurV2OrderNotOnBlur;
  } else if (kind == "BULK_APPROVALS_REQUEST") {
    return mojom::BlowfishWarningKind::kBulkApprovalsRequest;
  } else if (kind == "COMPROMISED_AUTHORITY_UPGRADE") {
    return mojom::BlowfishWarningKind::kCompromisedAuthorityUpgrade;
  } else if (kind == "COPY_CAT_DOMAIN") {
    return mojom::BlowfishWarningKind::kCopyCatDomain;
  } else if (kind == "COPY_CAT_IMAGE_UNRESPONSIVE_DOMAIN") {
    return mojom::BlowfishWarningKind::kCopyCatImageUnresponsiveDomain;
  } else if (kind == "DANGLING_APPROVAL") {
    return mojom::BlowfishWarningKind::kDanglingApproval;
  } else if (kind == "DEBUGGER_PAUSED") {
    return mojom::BlowfishWarningKind::kDebuggerPaused;
  } else if (kind == "DURABLE_NONCE") {
    return mojom::BlowfishWarningKind::kDurableNonce;
  } else if (kind == "ETH_SIGN_TX_HASH") {
    return mojom::BlowfishWarningKind::kEthSignTxHash;
  } else if (kind == "FORTA") {
    return mojom::BlowfishWarningKind::kForta;
  } else if (kind == "IMBALANCED_DOLLAR_VALUE") {
    return mojom::BlowfishWarningKind::kImbalancedDollarValue;
  } else if (kind == "KNOWN_MALICIOUS") {
    return mojom::BlowfishWarningKind::kKnownMalicious;
  } else if (kind == "MALICIOUS_PACKAGES") {
    return mojom::BlowfishWarningKind::kMaliciousPackages;
  } else if (kind == "MULTI_COPY_CAT_DOMAIN") {
    return mojom::BlowfishWarningKind::kMultiCopyCatDomain;
  } else if (kind == "NEW_DOMAIN") {
    return mojom::BlowfishWarningKind::kNewDomain;
  } else if (kind == "PERMIT_NO_EXPIRATION") {
    return mojom::BlowfishWarningKind::kPermitNoExpiration;
  } else if (kind == "PERMIT_UNLIMITED_ALLOWANCE") {
    return mojom::BlowfishWarningKind::kPermitUnlimitedAllowance;
  } else if (kind == "POISONED_ADDRESS") {
    return mojom::BlowfishWarningKind::kPoisonedAddress;
  } else if (kind == "REFERENCED_OFAC_ADDRESS") {
    return mojom::BlowfishWarningKind::kReferencedRestrictedAddress;
  } else if (kind == "SEMI_TRUSTED_BLOCKLIST_DOMAIN") {
    return mojom::BlowfishWarningKind::kSemiTrustedBlocklistDomain;
  } else if (kind == "SET_OWNER_AUTHORITY") {
    return mojom::BlowfishWarningKind::kSetOwnerAuthority;
  } else if (kind == "SUSPECTED_MALICIOUS") {
    return mojom::BlowfishWarningKind::kSuspectedMalicious;
  } else if (kind == "TOO_MANY_TRANSACTIONS") {
    return mojom::BlowfishWarningKind::kTooManyTransactions;
  } else if (kind == "TRADE_FOR_NOTHING") {
    return mojom::BlowfishWarningKind::kTradeForNothing;
  } else if (kind == "TRANSFERRING_ERC20_TO_OWN_CONTRACT") {
    return mojom::BlowfishWarningKind::kTransferringErc20ToOwnContract;
  } else if (kind == "TRANSFERRING_TOO_MUCH_SOL") {
    return mojom::BlowfishWarningKind::kTransferringTooMuchSol;
  } else if (kind == "TRANSFERS_MAJORITY_OF_YOUR_SOL") {
    return mojom::BlowfishWarningKind::kTransfersMajorityOfYourSol;
  } else if (kind == "TRUSTED_BLOCKLIST_DOMAIN") {
    return mojom::BlowfishWarningKind::kTrustedBlocklistDomain;
  } else if (kind == "UNLIMITED_ALLOWANCE_TO_NFTS") {
    return mojom::BlowfishWarningKind::kUnlimitedAllowanceToNfts;
  } else if (kind == "UNUSUAL_GAS_CONSUMPTION") {
    return mojom::BlowfishWarningKind::kUnusualGasConsumption;
  } else if (kind == "USER_ACCOUNT_OWNER_CHANGE") {
    return mojom::BlowfishWarningKind::kUserAccountOwnerChange;
  } else if (kind == "TRANSFER_TO_MINT_ACCOUNT") {
    return mojom::BlowfishWarningKind::kTransferToMintAccount;
  } else if (kind == "WHITELISTED_DOMAIN_CROSS_ORIGIN") {
    return mojom::BlowfishWarningKind::kWhitelistedDomainCrossOrigin;
  } else if (kind == "YAKOA_NFT_IP_INFRINGEMENT") {
    return mojom::BlowfishWarningKind::kYakoaNftIpInfringement;
  } else if (kind == "RELIABLE_SIMULATION_NOT_POSSIBLE") {
    return mojom::BlowfishWarningKind::kReliableSimulationNotPossible;
  } else if (kind == "INTERACTING_WITH_ACCOUNT_WITHOUT_ACTIVITY") {
    return mojom::BlowfishWarningKind::kInteractingWithAccountWithoutActivity;
  } else {
    return mojom::BlowfishWarningKind::kUnknown;
  }
}

mojom::BlowfishAssetPriceSource ParseAssetPriceSource(
    const simulation_responses::AssetPriceSource& source) {
  switch (source) {
    case simulation_responses::AssetPriceSource::kCoingecko:
      return mojom::BlowfishAssetPriceSource::kCoingecko;

    case simulation_responses::AssetPriceSource::kDefillama:
      return mojom::BlowfishAssetPriceSource::kDefillama;

    case simulation_responses::AssetPriceSource::kSimplehash:
      return mojom::BlowfishAssetPriceSource::kSimplehash;

    default:
      return mojom::BlowfishAssetPriceSource::kUnknown;
  }
}

mojom::BlowfishPricePtr ParsePrice(const base::Value& value) {
  if (value.is_dict()) {
    const auto& price_value =
        simulation_responses::Price::FromValue(value.GetDict());
    if (!price_value) {
      return nullptr;
    }

    return mojom::BlowfishPrice::New(ParseAssetPriceSource(price_value->source),
                                     price_value->updated_at,
                                     price_value->dollar_value_per_token);
  }

  return nullptr;
}

mojom::BlowfishSuggestedAction ParseBlowfishActionKind(
    const std::string& action) {
  if (action == "BLOCK") {
    return mojom::BlowfishSuggestedAction::kBlock;
  }
  if (action == "WARN") {
    return mojom::BlowfishSuggestedAction::kWarn;
  }
  if (action == "NONE") {
    return mojom::BlowfishSuggestedAction::kNone;
  }
  return mojom::BlowfishSuggestedAction::kNone;
}

std::vector<mojom::BlowfishWarningPtr> ParseWarnings(
    const std::vector<simulation_responses::Warning>& values) {
  std::vector<mojom::BlowfishWarningPtr> warnings;
  for (const auto& warning : values) {
    warnings.push_back(mojom::BlowfishWarning::New(
        ParseWarningSeverity(warning.severity), ParseWarningKind(warning.kind),
        warning.message));
  }
  return warnings;
}

std::optional<std::string> ParseNullableString(const base::Value& value) {
  if (value.is_none()) {
    return "";
  }

  if (value.is_string()) {
    return value.GetString();
  }

  return std::nullopt;
}

std::optional<std::string> ParseOptionalNullableString(
    const std::optional<base::Value>& value) {
  if (!value.has_value()) {
    return "";
  }

  return ParseNullableString(value.value());
}

}  // namespace

namespace evm {

namespace {

mojom::BlowfishEVMErrorKind ParseErrorKind(
    const simulation_responses::EVMErrorKind& kind) {
  switch (kind) {
    case simulation_responses::EVMErrorKind::kSimulationFailed:
      return mojom::BlowfishEVMErrorKind::kSimulationFailed;

    case simulation_responses::EVMErrorKind::kTransactionError:
      return mojom::BlowfishEVMErrorKind::kTransactionError;

    case simulation_responses::EVMErrorKind::kTransactionReverted:
      return mojom::BlowfishEVMErrorKind::kTransactionReverted;

    case simulation_responses::EVMErrorKind::kUnknownError:
    default:
      return mojom::BlowfishEVMErrorKind::kUnknownError;
  }
}

mojom::BlowfishEVMAddressKind ParseBlowfishAddressKind(
    const simulation_responses::EVMAddressKind& kind) {
  switch (kind) {
    case simulation_responses::EVMAddressKind::kAccount:
      return mojom::BlowfishEVMAddressKind::kAccount;

    default:
      return mojom::BlowfishEVMAddressKind::kUnknown;
  }
}

mojom::BlowfishEVMRawInfoKind ParseRawInfoKind(
    const simulation_responses::EVMRawInfoKind& kind) {
  switch (kind) {
    case simulation_responses::EVMRawInfoKind::kAnyNftFromCollectionTransfer:
      return mojom::BlowfishEVMRawInfoKind::kAnyNftFromCollectionTransfer;

    case simulation_responses::EVMRawInfoKind::kErc1155ApprovalForAll:
      return mojom::BlowfishEVMRawInfoKind::kErc1155ApprovalForAll;

    case simulation_responses::EVMRawInfoKind::kErc1155Transfer:
      return mojom::BlowfishEVMRawInfoKind::kErc1155Transfer;

    case simulation_responses::EVMRawInfoKind::kErc20Approval:
      return mojom::BlowfishEVMRawInfoKind::kErc20Approval;

    case simulation_responses::EVMRawInfoKind::kErc20Transfer:
      return mojom::BlowfishEVMRawInfoKind::kErc20Transfer;

    case simulation_responses::EVMRawInfoKind::kErc721Approval:
      return mojom::BlowfishEVMRawInfoKind::kErc721Approval;

    case simulation_responses::EVMRawInfoKind::kErc721ApprovalForAll:
      return mojom::BlowfishEVMRawInfoKind::kErc721ApprovalForAll;

    case simulation_responses::EVMRawInfoKind::kErc721Transfer:
      return mojom::BlowfishEVMRawInfoKind::kErc721Transfer;

    case simulation_responses::EVMRawInfoKind::kNativeAssetTransfer:
      return mojom::BlowfishEVMRawInfoKind::kNativeAssetTransfer;

    default:
      return mojom::BlowfishEVMRawInfoKind::kUnknown;
  }
}

mojom::BlowfishEVMCounterpartyPtr ParseCounterparty(
    const simulation_responses::EVMCounterparty& value) {
  return mojom::BlowfishEVMCounterparty::New(
      value.address, ParseBlowfishAddressKind(value.kind));
}

mojom::BlowfishEVMCounterpartyPtr ParseCounterparty(const base::Value& value) {
  if (!value.is_dict()) {
    return nullptr;
  }

  const auto& counterparty_value =
      simulation_responses::EVMCounterparty::FromValue(value.GetDict());
  if (!counterparty_value) {
    return nullptr;
  }

  return ParseCounterparty(counterparty_value.value());
}

mojom::BlowfishEVMAmountPtr ParseAmount(
    const simulation_responses::EVMAmount& value) {
  return mojom::BlowfishEVMAmount::New(value.before, value.after);
}

mojom::BlowfishEVMAssetPtr ParseAsset(
    const simulation_responses::EVMAsset& value) {
  auto asset = mojom::BlowfishEVMAsset::New();
  asset->address = value.address;

  if (auto symbol = ParseOptionalNullableString(value.symbol)) {
    asset->symbol = symbol.value();
  } else {
    return nullptr;
  }

  if (auto name = ParseOptionalNullableString(value.name)) {
    asset->name = name.value();
  } else {
    return nullptr;
  }

  if (auto collection = ParseOptionalNullableString(value.collection)) {
    asset->collection = collection.value();
  } else {
    return nullptr;
  }

  if (!base::StringToInt(value.decimals.value_or("0"), &asset->decimals)) {
    return nullptr;
  }

  asset->verified = value.verified.value_or(false);
  asset->lists = value.lists.value_or(std::vector<std::string>{});
  asset->image_url = ParseOptionalNullableString(value.image_url).value_or("");
  asset->price = ParsePrice(value.price);
  return asset;
}

mojom::BlowfishEVMStateChangeRawInfoPtr ParseStateChangeRawInfo(
    const simulation_responses::EVMStateChangeRawInfo& value) {
  if (!value.data.is_dict()) {
    return nullptr;
  }

  auto raw_info = mojom::BlowfishEVMStateChangeRawInfo::New();
  raw_info->kind = ParseRawInfoKind(value.kind);

  if (value.kind == simulation_responses::EVMRawInfoKind::kErc20Transfer) {
    auto data_value = simulation_responses::ERC20TransferData::FromValue(
        value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishERC20TransferData::New();
    data->amount = ParseAmount(data_value->amount);
    data->counterparty = ParseCounterparty(data_value->counterparty);

    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }

    raw_info->data =
        mojom::BlowfishEVMStateChangeRawInfoDataUnion::NewErc20TransferData(
            std::move(data));
  } else if (value.kind ==
             simulation_responses::EVMRawInfoKind::kErc20Approval) {
    auto data_value = simulation_responses::ERC20ApprovalData::FromValue(
        value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishERC20ApprovalData::New();
    if (auto counterparty = ParseCounterparty(data_value->owner)) {
      data->owner = std::move(counterparty);
    } else {
      return nullptr;
    }

    if (auto counterparty = ParseCounterparty(data_value->spender)) {
      data->spender = std::move(counterparty);
    } else {
      return nullptr;
    }

    data->amount = ParseAmount(data_value->amount);

    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }

    raw_info->data =
        mojom::BlowfishEVMStateChangeRawInfoDataUnion::NewErc20ApprovalData(
            std::move(data));
  } else if (value.kind ==
             simulation_responses::EVMRawInfoKind::kNativeAssetTransfer) {
    auto data_value = simulation_responses::NativeAssetTransferData::FromValue(
        value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishNativeAssetTransferData::New();
    data->amount = ParseAmount(data_value->amount);
    data->counterparty = ParseCounterparty(data_value->counterparty);
    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }

    raw_info->data = mojom::BlowfishEVMStateChangeRawInfoDataUnion::
        NewNativeAssetTransferData(std::move(data));
  } else if (value.kind ==
             simulation_responses::EVMRawInfoKind::kErc721Transfer) {
    auto data_value = simulation_responses::ERC721TransferData::FromValue(
        value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishERC721TransferData::New();
    data->amount = ParseAmount(data_value->amount);
    data->counterparty = ParseCounterparty(data_value->counterparty);
    data->metadata =
        mojom::BlowfishEVMMetadata::New(data_value->metadata.raw_image_url);

    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }
    if (auto token_id = ParseNullableString(data_value->token_id)) {
      data->asset->token_id = token_id.value();
    } else {
      return nullptr;
    }

    raw_info->data =
        mojom::BlowfishEVMStateChangeRawInfoDataUnion::NewErc721TransferData(
            std::move(data));
  } else if (value.kind ==
             simulation_responses::EVMRawInfoKind::kErc721Approval) {
    auto data_value = simulation_responses::ERC721ApprovalData::FromValue(
        value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishERC721ApprovalData::New();
    data->amount = ParseAmount(data_value->amount);
    data->metadata =
        mojom::BlowfishEVMMetadata::New(data_value->metadata.raw_image_url);

    if (auto counterparty = ParseCounterparty(data_value->owner)) {
      data->owner = std::move(counterparty);
    } else {
      return nullptr;
    }

    if (auto counterparty = ParseCounterparty(data_value->spender)) {
      data->spender = std::move(counterparty);
    } else {
      return nullptr;
    }

    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }
    if (auto token_id = ParseNullableString(data_value->token_id)) {
      data->asset->token_id = token_id.value();
    } else {
      return nullptr;
    }

    raw_info->data =
        mojom::BlowfishEVMStateChangeRawInfoDataUnion::NewErc721ApprovalData(
            std::move(data));
  } else if (value.kind ==
             simulation_responses::EVMRawInfoKind::kErc721ApprovalForAll) {
    auto data_value = simulation_responses::ERC721ApprovalForAllData::FromValue(
        value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishERC721ApprovalForAllData::New();
    data->amount = ParseAmount(data_value->amount);

    if (auto counterparty = ParseCounterparty(data_value->owner)) {
      data->owner = std::move(counterparty);
    } else {
      return nullptr;
    }

    if (auto counterparty = ParseCounterparty(data_value->spender)) {
      data->spender = std::move(counterparty);
    } else {
      return nullptr;
    }

    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }

    raw_info->data = mojom::BlowfishEVMStateChangeRawInfoDataUnion::
        NewErc721ApprovalForAllData(std::move(data));
  } else if (value.kind ==
             simulation_responses::EVMRawInfoKind::kErc1155Transfer) {
    auto data_value = simulation_responses::ERC1155TransferData::FromValue(
        value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishERC1155TransferData::New();
    data->amount = ParseAmount(data_value->amount);
    data->metadata =
        mojom::BlowfishEVMMetadata::New(data_value->metadata.raw_image_url);
    data->counterparty = ParseCounterparty(data_value->counterparty);

    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }
    if (auto token_id = ParseNullableString(data_value->token_id)) {
      data->asset->token_id = token_id.value();
    } else {
      return nullptr;
    }

    raw_info->data =
        mojom::BlowfishEVMStateChangeRawInfoDataUnion::NewErc1155TransferData(
            std::move(data));
  } else if (value.kind ==
             simulation_responses::EVMRawInfoKind::kErc1155ApprovalForAll) {
    auto data_value =
        simulation_responses::ERC1155ApprovalForAllData::FromValue(
            value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishERC1155ApprovalForAllData::New();
    data->amount = ParseAmount(data_value->amount);

    if (auto counterparty = ParseCounterparty(data_value->owner)) {
      data->owner = std::move(counterparty);
    } else {
      return nullptr;
    }

    if (auto counterparty = ParseCounterparty(data_value->spender)) {
      data->spender = std::move(counterparty);
    } else {
      return nullptr;
    }

    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }

    raw_info->data = mojom::BlowfishEVMStateChangeRawInfoDataUnion::
        NewErc1155ApprovalForAllData(std::move(data));
  } else {
    return nullptr;
  }

  return raw_info;
}

mojom::BlowfishEVMStateChangePtr ParseStateChange(const base::Value& value) {
  if (!value.is_dict()) {
    return nullptr;
  }

  auto state_change_value =
      simulation_responses::EVMStateChange::FromValue(value.GetDict());
  if (!state_change_value) {
    return nullptr;
  }

  auto state_change = mojom::BlowfishEVMStateChange::New();
  state_change->human_readable_diff = state_change_value->human_readable_diff;

  if (auto raw_info = ParseStateChangeRawInfo(state_change_value->raw_info)) {
    state_change->raw_info = std::move(raw_info);
  } else {
    return nullptr;
  }

  return state_change;
}

}  // namespace

mojom::EVMSimulationResponsePtr ParseSimulationResponse(
    const base::Value& json_value,
    const std::string& user_account) {
  // {
  //   "action": "NONE",
  //   "warnings": [],
  //   "simulationResults": {
  //     "aggregated": {
  //       "expectedStateChanges": {
  //         "0x397ff1542f962076d0bfe58ea045ffa2d347aca0": [
  //           {
  //             "humanReadableDiff": "Send 1 ETH",
  //             "rawInfo": {
  //               "kind": "NATIVE_ASSET_TRANSFER",
  //               "data": {
  //                 "amount": {
  //                   "after": "1182957389356504134754",
  //                   "before": "1183957389356504134754"
  //                 },
  //                 "counterparty": {
  //                   "kind": "ACCOUNT",
  //                   "address": "0xd8da6bf26964af9d7eed9e03e53415d37aa96045"
  //                 },
  //                 "asset": {
  //                   "address": "0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee",
  //                   "symbol": "ETH",
  //                   "name": "Ether",
  //                   "decimals": "18",
  //                   "verified": true,
  //                   "imageUrl": "https://eth.png",
  //                   "price": {
  //                     "source": "Coingecko",
  //                     "updatedAt": "1681958792",
  //                     "dollarValuePerToken": "1945.92"
  //                   }
  //                 }
  //               }
  //             }
  //           }
  //         ]
  //       }
  //     }
  //   }
  // }
  if (!json_value.is_dict()) {
    return nullptr;
  }

  auto simulation_response_value =
      simulation_responses::EVMSimulationResponse::FromValue(
          json_value.GetDict());
  if (!simulation_response_value) {
    return nullptr;
  }

  auto simulation_response = mojom::EVMSimulationResponse::New();
  simulation_response->action =
      ParseBlowfishActionKind(simulation_response_value->action);
  simulation_response->warnings =
      ParseWarnings(simulation_response_value->warnings);

  // Parse nullable field "error" of type EVMError.
  if (simulation_response_value->simulation_results.aggregated.error
          .is_dict()) {
    const auto& error_value = simulation_responses::EVMError::FromValue(
        simulation_response_value->simulation_results.aggregated.error
            .GetDict());
    if (!error_value) {
      return nullptr;
    }

    simulation_response->error = mojom::BlowfishEVMError::New(
        ParseErrorKind(error_value->kind), error_value->human_readable_error);
  } else if (simulation_response_value->simulation_results.aggregated.error
                 .is_none()) {
    simulation_response->error = nullptr;
  } else {
    return nullptr;
  }

  if (!simulation_response_value->simulation_results.aggregated
           .expected_state_changes.is_dict()) {
    return nullptr;
  }

  auto& expected_state_changes_value =
      simulation_response_value->simulation_results.aggregated
          .expected_state_changes.GetDict();

  auto* account_state_changes_value =
      expected_state_changes_value.FindList(user_account);
  if (!account_state_changes_value) {
    account_state_changes_value =
        expected_state_changes_value.FindList(base::ToLowerASCII(user_account));
    if (!account_state_changes_value) {
      return simulation_response;
    }
  }

  for (const auto& state_change_value : *account_state_changes_value) {
    if (auto state_change = ParseStateChange(state_change_value)) {
      simulation_response->expected_state_changes.push_back(
          std::move(state_change));
    } else {
      return nullptr;
    }
  }

  return simulation_response;
}

namespace {

// Transfer(address,address,uint256). ERC-20 has 3 topics, ERC-721 has 4.
// eth_simulateV1 also emits it for native transfers, from a native transfer
// log address.
constexpr char kTransferTopic[] =
    "0xddf252ad1be2c89b69c2b068fc378daa952ba7f163c4a11628f55a4df523b3ef";
// Approval(address,address,uint256). ERC-20 has 3 topics, ERC-721 has 4.
constexpr char kApprovalTopic[] =
    "0x8c5be1e5ebec7d5bd14f71427d1e84f3dd0314c0f7b2291e5b200ac8c7c3b925";
// ApprovalForAll(address,address,bool)
constexpr char kApprovalForAllTopic[] =
    "0x17307eab39ab6107e8899845ad3d59bd9653f200f220920489ca2b5937696c31";
// TransferSingle(address,address,address,uint256,uint256)
constexpr char kTransferSingleTopic[] =
    "0xc3d58168c5ae7397731d063d5bbf3d657854427343f4c083240f7aacaa2d0f62";
// TransferBatch(address,address,address,uint256[],uint256[])
constexpr char kTransferBatchTopic[] =
    "0x4a39dc06d4c0dbc64b70af90fd698a233a518aa5d07e595d983b8c0526c8f7fb";
// WETH9 Deposit(address,uint256)
constexpr char kDepositTopic[] =
    "0xe1fffcc4923d04b559f4d29a8bfc6cda04eb5b0d3c460751c2402c5c5cc9109c";
// WETH9 Withdrawal(address,uint256)
constexpr char kWithdrawalTopic[] =
    "0x7fcf532c15f0a6db0bd6d0e038bea71d30d808c7d98cb3bf7268a95bf5081b65";

// Native transfer log addresses. traceTransfers logs native transfers from
// the first. Once EIP-7708 (Amsterdam) is active, the protocol logs them from
// the second instead, and traceTransfers adds none.
constexpr char kTraceTransfersLogAddress[] =
    "0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee";
constexpr char kEip7708TransferLogAddress[] =
    "0xfffffffffffffffffffffffffffffffffffffffe";

// "0x" followed by a 32 byte word.
constexpr size_t kWordLength = 66;

using AssetKind = mojom::EvmSimulationAssetKind;
using ApprovalKind = mojom::EvmSimulationApprovalKind;

// (kind, contract, spender, token id)
using ApprovalKey =
    std::tuple<ApprovalKind, std::string, std::string, uint256_t>;
using Approvals = std::map<ApprovalKey, mojom::EvmSimulationApprovalPtr>;

bool IsNativeTransferLog(const Log& log) {
  return base::EqualsCaseInsensitiveASCII(log.address,
                                          kTraceTransfersLogAddress) ||
         base::EqualsCaseInsensitiveASCII(log.address,
                                          kEip7708TransferLogAddress);
}

// Whether `log` is the event `topic` with `topic_count` topics.
bool IsEvent(const Log& log, std::string_view topic, size_t topic_count) {
  return !log.topics.empty() && log.topics.size() == topic_count &&
         base::EqualsCaseInsensitiveASCII(log.topics[0], topic);
}

// Decodes an address from a 32 byte word, such as a log topic.
std::optional<std::string> WordToAddress(std::string_view word) {
  auto bytes = PrefixedHexStringToBytes(word);
  auto address = bytes ? eth_abi::ExtractAddress(*bytes) : std::nullopt;
  return address ? std::optional(address->ToHex()) : std::nullopt;
}

// Converts a decoded uint256, or array of them, to a list.
std::optional<std::vector<uint256_t>> ToUint256List(const base::Value& value) {
  auto parse = [](const base::Value& item) {
    auto number = item.GetIfStr();
    return number ? HexValueToUint256(*number) : std::nullopt;
  };
  const auto* list = value.GetIfList();
  if (!list) {
    auto parsed = parse(value);
    return parsed ? std::optional(std::vector<uint256_t>{*parsed})
                  : std::nullopt;
  }
  std::vector<uint256_t> result;
  for (const auto& item : *list) {
    auto parsed = parse(item);
    if (!parsed) {
      return std::nullopt;
    }
    result.push_back(*parsed);
  }
  return result;
}

// Decodes the ids of an ERC-1155 TransferSingle or TransferBatch event.
std::optional<std::vector<uint256_t>> DecodeErc1155TransferIds(
    std::string_view data,
    bool batch) {
  auto bytes = PrefixedHexStringToBytes(data);
  if (!bytes) {
    return std::nullopt;
  }
  auto element_type = [batch] {
    return batch ? eth_abi::Array().SetArrayType(eth_abi::Uint(256)).build()
                 : eth_abi::Uint(256);
  };
  auto decoded = ABIDecode(eth_abi::Tuple()
                               .AddTupleType(element_type())
                               .AddTupleType(element_type())
                               .build(),
                           *bytes);
  if (!decoded || decoded->size() != 2) {
    return std::nullopt;
  }
  auto ids = ToUint256List((*decoded)[0]);
  auto values = ToUint256List((*decoded)[1]);
  if (!ids || !values || ids->size() != values->size()) {
    return std::nullopt;
  }
  return ids;
}

// Decoded log events. Each FromLog() returns nullopt if `log` is another event
// or is malformed.

// A native transfer, which eth_simulateV1 logs as Transfer(from, to, value)
// from a native transfer log address. The node makes those logs, so contracts
// can't forge them.
struct NativeTransferEvent {
  static std::optional<NativeTransferEvent> FromLog(const Log& log) {
    if (!IsNativeTransferLog(log) || !IsEvent(log, kTransferTopic, 3)) {
      return std::nullopt;
    }
    auto from = WordToAddress(log.topics[1]);
    auto to = WordToAddress(log.topics[2]);
    auto value = HexValueToUint256(log.data);
    if (!from || !to || !value) {
      return std::nullopt;
    }
    return NativeTransferEvent{std::move(*from), std::move(*to), *value};
  }

  std::string from;
  std::string to;
  uint256_t value = 0;
};

// ERC-20 Transfer(from, to, value). The value is left out, since token
// balances are read instead.
struct Erc20TransferEvent {
  static std::optional<Erc20TransferEvent> FromLog(const Log& log) {
    if (IsNativeTransferLog(log) || !IsEvent(log, kTransferTopic, 3)) {
      return std::nullopt;
    }
    auto from = WordToAddress(log.topics[1]);
    auto to = WordToAddress(log.topics[2]);
    if (!from || !to) {
      return std::nullopt;
    }
    return Erc20TransferEvent{std::move(*from), std::move(*to)};
  }

  std::string from;
  std::string to;
};

// ERC-721 Transfer(from, to, token_id).
struct Erc721TransferEvent {
  static std::optional<Erc721TransferEvent> FromLog(const Log& log) {
    if (!IsEvent(log, kTransferTopic, 4)) {
      return std::nullopt;
    }
    auto from = WordToAddress(log.topics[1]);
    auto to = WordToAddress(log.topics[2]);
    auto token_id = HexValueToUint256(log.topics[3]);
    if (!from || !to || !token_id) {
      return std::nullopt;
    }
    return Erc721TransferEvent{std::move(*from), std::move(*to), *token_id};
  }

  std::string from;
  std::string to;
  uint256_t token_id = 0;
};

// ERC-1155 TransferSingle(operator, from, to, id, value) or
// TransferBatch(operator, from, to, ids, values).
struct Erc1155TransferEvent {
  static std::optional<Erc1155TransferEvent> FromLog(const Log& log) {
    const bool batch = IsEvent(log, kTransferBatchTopic, 4);
    if (!batch && !IsEvent(log, kTransferSingleTopic, 4)) {
      return std::nullopt;
    }
    auto from = WordToAddress(log.topics[2]);
    auto to = WordToAddress(log.topics[3]);
    auto ids = DecodeErc1155TransferIds(log.data, batch);
    if (!from || !to || !ids) {
      return std::nullopt;
    }
    return Erc1155TransferEvent{std::move(*from), std::move(*to),
                                std::move(*ids)};
  }

  std::string from;
  std::string to;
  std::vector<uint256_t> ids;
};

// WETH9 Deposit(to, value) or Withdrawal(from, value). WETH9 mints and burns
// with these instead of a Transfer.
struct WethDepositOrWithdrawalEvent {
  static std::optional<WethDepositOrWithdrawalEvent> FromLog(const Log& log) {
    if (!IsEvent(log, kDepositTopic, 2) && !IsEvent(log, kWithdrawalTopic, 2)) {
      return std::nullopt;
    }
    auto account = WordToAddress(log.topics[1]);
    if (!account) {
      return std::nullopt;
    }
    return WethDepositOrWithdrawalEvent{std::move(*account)};
  }

  std::string account;
};

// ERC-20 Approval(owner, spender, value). The value is left out, since
// allowances are read instead.
struct Erc20ApprovalEvent {
  static std::optional<Erc20ApprovalEvent> FromLog(const Log& log) {
    if (!IsEvent(log, kApprovalTopic, 3)) {
      return std::nullopt;
    }
    auto owner = WordToAddress(log.topics[1]);
    auto spender = WordToAddress(log.topics[2]);
    if (!owner || !spender) {
      return std::nullopt;
    }
    return Erc20ApprovalEvent{std::move(*owner), std::move(*spender)};
  }

  std::string owner;
  std::string spender;
};

// ERC-721 Approval(owner, approved, token_id).
struct Erc721ApprovalEvent {
  static std::optional<Erc721ApprovalEvent> FromLog(const Log& log) {
    if (!IsEvent(log, kApprovalTopic, 4)) {
      return std::nullopt;
    }
    auto owner = WordToAddress(log.topics[1]);
    auto approved = WordToAddress(log.topics[2]);
    auto token_id = HexValueToUint256(log.topics[3]);
    if (!owner || !approved || !token_id) {
      return std::nullopt;
    }
    return Erc721ApprovalEvent{std::move(*owner), std::move(*approved),
                               *token_id};
  }

  std::string owner;
  std::string approved;
  uint256_t token_id = 0;
};

// ApprovalForAll(owner, operator, approved).
struct ApprovalForAllEvent {
  static std::optional<ApprovalForAllEvent> FromLog(const Log& log) {
    if (!IsEvent(log, kApprovalForAllTopic, 3)) {
      return std::nullopt;
    }
    auto owner = WordToAddress(log.topics[1]);
    auto operator_address = WordToAddress(log.topics[2]);
    auto approved = HexValueToUint256(log.data);
    if (!owner || !operator_address || !approved) {
      return std::nullopt;
    }
    return ApprovalForAllEvent{std::move(*owner), std::move(*operator_address),
                               *approved != 0};
  }

  std::string owner;
  std::string operator_address;
  bool approved = false;
};

// The change from `before` to `after`, or null if there is none.
mojom::EvmSimulationBalanceChangePtr MakeBalanceChange(AssetKind kind,
                                                       std::string contract,
                                                       std::string token_id,
                                                       uint256_t before,
                                                       uint256_t after) {
  if (before == after) {
    return nullptr;
  }
  const bool is_incoming = after > before;
  return mojom::EvmSimulationBalanceChange::New(
      kind, std::move(contract), std::move(token_id),
      Uint256ValueToHex(is_incoming ? after - before : before - after),
      is_incoming);
}

struct NativeTotals {
  uint256_t incoming = 0;
  uint256_t outgoing = 0;
};

// The native amounts the account receives and sends, from the native transfer
// logs. Returns nullopt if a total overflows, which real amounts can't.
std::optional<NativeTotals> GetNativeTotals(const std::vector<Log>& logs,
                                            const std::string& account) {
  base::CheckedNumeric<uint256_t> incoming = 0;
  base::CheckedNumeric<uint256_t> outgoing = 0;
  for (const auto& log : logs) {
    auto transfer = NativeTransferEvent::FromLog(log);
    if (!transfer) {
      continue;
    }
    if (transfer->from == account) {
      outgoing += transfer->value;
    }
    if (transfer->to == account) {
      incoming += transfer->value;
    }
  }
  if (!incoming.IsValid() || !outgoing.IsValid()) {
    return std::nullopt;
  }
  return NativeTotals{incoming.ValueOrDie(), outgoing.ValueOrDie()};
}

// The account's balance of `asset` from a balance probe's result. For ERC-721
// it is 1 if the account owns the token, else 0. Returns nullopt if the token
// didn't answer.
std::optional<uint256_t> GetProbedBalance(const EvmSimulationAsset& asset,
                                          const EthSimulateV1CallResult& probe,
                                          const std::string& account) {
  const bool answered =
      probe.success && probe.return_data.size() >= kWordLength;
  std::string_view word =
      answered ? std::string_view(probe.return_data).substr(0, kWordLength)
               : std::string_view();
  if (asset.kind == AssetKind::kErc721) {
    // ownerOf reverts for tokens that don't exist, such as burned ones.
    return answered && WordToAddress(word) == account ? 1 : 0;
  }
  return answered ? HexValueToUint256(word) : std::nullopt;
}

// An ERC-721 token has one approved address, so its key leaves out the
// spender.
ApprovalKey MakeApprovalKey(ApprovalKind kind,
                            const std::string& contract,
                            const std::string& spender,
                            uint256_t token_id) {
  return {kind, contract, kind == ApprovalKind::kErc721 ? "" : spender,
          token_id};
}

void SetApproval(Approvals& approvals,
                 ApprovalKind kind,
                 const std::string& contract,
                 const std::string& spender,
                 uint256_t token_id,
                 std::string amount,
                 bool approved) {
  approvals.insert_or_assign(
      MakeApprovalKey(kind, contract, spender, token_id),
      mojom::EvmSimulationApproval::New(
          kind, contract, spender,
          kind == ApprovalKind::kErc721 ? Uint256ValueToHex(token_id) : "",
          std::move(amount), approved));
}

// The account's ERC-721 and ApprovalForAll approvals as `logs` leave them.
// ERC-20 allowances are read instead.
Approvals GetLoggedApprovals(const std::vector<Log>& logs,
                             const std::string& account) {
  Approvals approvals;
  for (const auto& log : logs) {
    const auto contract = base::ToLowerASCII(log.address);
    if (auto transfer = Erc721TransferEvent::FromLog(log)) {
      // Transfers clear the token's approval, and not all tokens log that.
      if (transfer->from == account) {
        approvals.erase(MakeApprovalKey(ApprovalKind::kErc721, contract, "",
                                        transfer->token_id));
      }
    } else if (auto approval = Erc721ApprovalEvent::FromLog(log)) {
      if (approval->owner == account) {
        // Approving the zero address clears the token's approval.
        if (approval->approved == EthAddress::ZeroAddress().ToHex()) {
          approvals.erase(MakeApprovalKey(ApprovalKind::kErc721, contract, "",
                                          approval->token_id));
        } else {
          SetApproval(approvals, ApprovalKind::kErc721, contract,
                      approval->approved, approval->token_id, "", true);
        }
      }
    } else if (auto approval_for_all = ApprovalForAllEvent::FromLog(log)) {
      if (approval_for_all->owner == account) {
        SetApproval(approvals, ApprovalKind::kApprovalForAll, contract,
                    approval_for_all->operator_address, 0, "",
                    approval_for_all->approved);
      }
    }
  }
  return approvals;
}

// Whether the account sends ERC-20 `contract` tokens in `logs`.
bool SendsErc20(const std::vector<Log>& logs,
                const std::string& contract,
                const std::string& account) {
  return std::ranges::any_of(logs, [&](const Log& log) {
    auto transfer = Erc20TransferEvent::FromLog(log);
    return transfer && transfer->from == account &&
           base::EqualsCaseInsensitiveASCII(log.address, contract);
  });
}

}  // namespace

std::vector<EvmSimulationAsset> GetEthSimulateV1Assets(
    const EthSimulateV1CallResult& call,
    std::string_view account_address) {
  const auto account = base::ToLowerASCII(account_address);
  auto involves_account = [&account](const auto& transfer) {
    return transfer.from == account || transfer.to == account;
  };

  // Each asset once, in the order the logs first name it. The order doesn't
  // matter as long as the probes follow it.
  std::vector<EvmSimulationAsset> assets;
  auto add = [&assets](EvmSimulationAsset asset) {
    if (!std::ranges::contains(assets, asset)) {
      assets.push_back(std::move(asset));
    }
  };
  for (const auto& log : call.logs) {
    const auto contract = base::ToLowerASCII(log.address);
    if (auto transfer = Erc20TransferEvent::FromLog(log)) {
      if (involves_account(*transfer)) {
        add({AssetKind::kErc20, contract});
      }
    } else if (auto nft_transfer = Erc721TransferEvent::FromLog(log)) {
      if (involves_account(*nft_transfer)) {
        add({AssetKind::kErc721, contract, nft_transfer->token_id});
      }
    } else if (auto multi_transfer = Erc1155TransferEvent::FromLog(log)) {
      if (involves_account(*multi_transfer)) {
        for (const auto& id : multi_transfer->ids) {
          add({AssetKind::kErc1155, contract, id});
        }
      }
    } else if (auto weth = WethDepositOrWithdrawalEvent::FromLog(log)) {
      if (weth->account == account) {
        add({AssetKind::kErc20, contract});
      }
    } else if (auto approval = Erc20ApprovalEvent::FromLog(log)) {
      // Tokens also emit Approval when an allowance is spent, so the allowance
      // is read to tell a grant from a spend.
      if (approval->owner == account) {
        add({AssetKind::kErc20, contract, 0, std::move(approval->spender)});
      }
    }
  }
  return assets;
}

mojom::EvmSimulationResultPtr ParseEthSimulateV1Result(
    base::span<const EthSimulateV1CallResult> calls,
    base::span<const EvmSimulationAsset> assets,
    std::string_view account_address) {
  // `calls` has 2n + 1 entries, n = assets.size():
  //   0 .. n-1     before_probes  probes of assets[0 .. n-1], before the tx
  //   n            tx_call        the transaction
  //   n+1 .. 2n    after_probes   probes of assets[0 .. n-1], after the tx
  const size_t asset_count = assets.size();
  if (calls.size() != 2 * asset_count + 1) {
    return nullptr;
  }
  const auto before_probes = calls.first(asset_count);
  const auto& tx_call = calls[asset_count];
  const auto after_probes = calls.last(asset_count);
  auto result = mojom::EvmSimulationResult::New();
  if (!tx_call.success) {
    result->revert_reason = tx_call.revert_reason;
    return result;
  }
  // If the chain moved on since `assets` were found, the transaction can
  // change others, which would be left out.
  if (!std::ranges::all_of(GetEthSimulateV1Assets(tx_call, account_address),
                           [&](const auto& asset) {
                             return std::ranges::contains(assets, asset);
                           })) {
    return nullptr;
  }

  const auto account = base::ToLowerASCII(account_address);
  const auto native = GetNativeTotals(tx_call.logs, account);
  if (!native) {
    return nullptr;
  }
  result->success = true;
  if (auto change = MakeBalanceChange(AssetKind::kNative, "", "",
                                      native->outgoing, native->incoming)) {
    result->balance_changes.push_back(std::move(change));
  }
  Approvals approvals = GetLoggedApprovals(tx_call.logs, account);
  for (size_t i = 0; i < asset_count; ++i) {
    const auto& asset = assets[i];
    auto before = GetProbedBalance(asset, before_probes[i], account);
    auto after = GetProbedBalance(asset, after_probes[i], account);
    // Real tokens always answer, so one that doesn't is left out.
    if (!before || !after) {
      continue;
    }
    if (!asset.spender.empty()) {
      // Spending lowers an allowance too, so only a raise, or a drop to zero
      // without the account sending the token, is an approval.
      if (*after > *before ||
          (*after == 0 && *before != 0 &&
           !SendsErc20(tx_call.logs, asset.contract_address, account))) {
        SetApproval(approvals, ApprovalKind::kErc20, asset.contract_address,
                    asset.spender, 0, Uint256ValueToHex(*after), true);
      }
      continue;
    }
    if (auto change = MakeBalanceChange(asset.kind, asset.contract_address,
                                        asset.kind == AssetKind::kErc20
                                            ? ""
                                            : Uint256ValueToHex(asset.token_id),
                                        *before, *after)) {
      result->balance_changes.push_back(std::move(change));
    }
  }
  for (auto& [key, approval] : approvals) {
    result->approvals.push_back(std::move(approval));
  }
  return result;
}

}  // namespace evm

namespace solana {

namespace {

mojom::BlowfishMetaplexTokenStandardKind ParseMetaplexTokenStandard(
    const std::optional<base::Value>& value) {
  if (!value || value->is_none() || !value->is_string()) {
    return mojom::BlowfishMetaplexTokenStandardKind::kUnknown;
  }

  const auto& kind =
      simulation_responses::ParseMetaplexTokenStandardKind(value->GetString());
  switch (kind) {
    case simulation_responses::MetaplexTokenStandardKind::kFungible:
      return mojom::BlowfishMetaplexTokenStandardKind::kFungible;

    case simulation_responses::MetaplexTokenStandardKind::kFungibleAsset:
      return mojom::BlowfishMetaplexTokenStandardKind::kFungibleAsset;

    case simulation_responses::MetaplexTokenStandardKind::kNonFungible:
      return mojom::BlowfishMetaplexTokenStandardKind::kNonFungible;

    case simulation_responses::MetaplexTokenStandardKind::kNonFungibleEdition:
      return mojom::BlowfishMetaplexTokenStandardKind::kNonFungibleEdition;

    default:
      return mojom::BlowfishMetaplexTokenStandardKind::kUnknown;
  }
}

mojom::BlowfishSolanaRawInfoKind ParseRawInfoKind(
    const simulation_responses::SolanaRawInfoKind& kind) {
  switch (kind) {
    case simulation_responses::SolanaRawInfoKind::kSolStakeAuthorityChange:
      return mojom::BlowfishSolanaRawInfoKind::kSolStakeAuthorityChange;

    case simulation_responses::SolanaRawInfoKind::kSolTransfer:
      return mojom::BlowfishSolanaRawInfoKind::kSolTransfer;

    case simulation_responses::SolanaRawInfoKind::kSplApproval:
      return mojom::BlowfishSolanaRawInfoKind::kSplApproval;

    case simulation_responses::SolanaRawInfoKind::kSplTransfer:
      return mojom::BlowfishSolanaRawInfoKind::kSplTransfer;

    case simulation_responses::SolanaRawInfoKind::kUserAccountOwnerChange:
      return mojom::BlowfishSolanaRawInfoKind::kUserAccountOwnerChange;

    default:
      return mojom::BlowfishSolanaRawInfoKind::kUnknown;
  }
}

mojom::BlowfishDiffSign ParseDiffSign(
    const simulation_responses::DiffSign& sign) {
  switch (sign) {
    case simulation_responses::DiffSign::kMinus:
      return mojom::BlowfishDiffSign::kMinus;

    case simulation_responses::DiffSign::kPlus:
    default:
      return mojom::BlowfishDiffSign::kPlus;
  }
}

mojom::BlowfishSolanaDiffPtr ParseDiff(
    const simulation_responses::SolanaDiff& value) {
  auto diff = mojom::BlowfishSolanaDiff::New();
  diff->sign = ParseDiffSign(value.sign);
  uint64_t check_uint64_t = 0;
  if (!base::StringToUint64(value.digits, &check_uint64_t)) {
    return nullptr;
  } else {
    diff->digits = value.digits;
  }

  return diff;
}

mojom::BlowfishSolanaAssetPtr ParseAsset(
    const simulation_responses::SolanaAsset& value) {
  auto asset = mojom::BlowfishSolanaAsset::New();

  asset->symbol = value.symbol;
  asset->name = value.name;
  asset->mint = value.mint.value_or("");

  if (!base::StringToInt(value.decimals, &asset->decimals)) {
    return nullptr;
  }

  asset->image_url = ParseOptionalNullableString(value.image_url).value_or("");
  asset->price = ParsePrice(value.price);

  asset->metaplex_token_standard =
      ParseMetaplexTokenStandard(value.metaplex_token_standard);

  return asset;
}

mojom::BlowfishSolanaStakeAuthoritiesPtr ParseStakeAuthorities(
    const simulation_responses::SolanaStakeAuthorities& value) {
  auto authorities = mojom::BlowfishSolanaStakeAuthorities::New();
  authorities->staker = value.staker;
  authorities->withdrawer = value.withdrawer;
  return authorities;
}

mojom::BlowfishSolanaStateChangeRawInfoPtr ParseStateChangeRawInfo(
    const simulation_responses::SolanaStateChangeRawInfo& value) {
  if (!value.data.is_dict()) {
    return nullptr;
  }

  auto raw_info = mojom::BlowfishSolanaStateChangeRawInfo::New();
  raw_info->kind = ParseRawInfoKind(value.kind);

  if (value.kind == simulation_responses::SolanaRawInfoKind::kSolTransfer) {
    auto data_value =
        simulation_responses::SOLTransferData::FromValue(value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishSOLTransferData::New();

    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }

    if (auto diff = ParseDiff(data_value->diff)) {
      data->diff = std::move(diff);
    } else {
      return nullptr;
    }

    raw_info->data =
        mojom::BlowfishSolanaStateChangeRawInfoDataUnion::NewSolTransferData(
            std::move(data));
  } else if (value.kind ==
             simulation_responses::SolanaRawInfoKind::kSplTransfer) {
    auto data_value =
        simulation_responses::SPLTransferData::FromValue(value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishSPLTransferData::New();

    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }

    if (auto diff = ParseDiff(data_value->diff)) {
      data->diff = std::move(diff);
    } else {
      return nullptr;
    }

    data->counterparty =
        ParseNullableString(data_value->counterparty).value_or("");

    raw_info->data =
        mojom::BlowfishSolanaStateChangeRawInfoDataUnion::NewSplTransferData(
            std::move(data));
  } else if (value.kind ==
             simulation_responses::SolanaRawInfoKind::kSplApproval) {
    auto data_value =
        simulation_responses::SPLApprovalData::FromValue(value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishSPLApprovalData::New();
    data->delegate = data_value->delegate;

    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }

    if (auto diff = ParseDiff(data_value->diff)) {
      data->diff = std::move(diff);
    } else {
      return nullptr;
    }

    raw_info->data =
        mojom::BlowfishSolanaStateChangeRawInfoDataUnion::NewSplApprovalData(
            std::move(data));
  } else if (value.kind == simulation_responses::SolanaRawInfoKind::
                               kSolStakeAuthorityChange) {
    auto data_value =
        simulation_responses::SOLStakeAuthorityChangeData::FromValue(
            value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishSOLStakeAuthorityChangeData::New();
    data->stake_account = data_value->stake_account;
    data->current_authorities =
        ParseStakeAuthorities(data_value->current_authorities);
    data->future_authorities =
        ParseStakeAuthorities(data_value->future_authorities);

    if (auto asset = ParseAsset(data_value->asset)) {
      data->asset = std::move(asset);
    } else {
      return nullptr;
    }

    uint64_t check_uint64_t = 0;
    if (!base::StringToUint64(data_value->sol_staked, &check_uint64_t)) {
      return nullptr;
    } else {
      data->sol_staked = data_value->sol_staked;
    }

    raw_info->data = mojom::BlowfishSolanaStateChangeRawInfoDataUnion::
        NewSolStakeAuthorityChangeData(std::move(data));
  } else if (value.kind ==
             simulation_responses::SolanaRawInfoKind::kUserAccountOwnerChange) {
    auto data_value =
        simulation_responses::SolanaUserAccountOwnerChangeData::FromValue(
            value.data.GetDict());
    if (!data_value) {
      return nullptr;
    }

    auto data = mojom::BlowfishSolanaUserAccountOwnerChangeData::New();
    data->account = data_value->account;
    data->current_owner = data_value->current_owner;
    data->future_owner = data_value->future_owner;

    raw_info->data = mojom::BlowfishSolanaStateChangeRawInfoDataUnion::
        NewUserAccountOwnerChangeData(std::move(data));
  } else {
    return nullptr;
  }

  return raw_info;
}

mojom::BlowfishSuggestedColor ParseSuggestedColor(
    const simulation_responses::SuggestedColor& color) {
  switch (color) {
    case simulation_responses::SuggestedColor::kCredit:
      return mojom::BlowfishSuggestedColor::kCredit;

    case simulation_responses::SuggestedColor::kDebit:
      return mojom::BlowfishSuggestedColor::kDebit;

    case simulation_responses::SuggestedColor::kInfo:
    default:
      return mojom::BlowfishSuggestedColor::kInfo;
  }
}

// Detects documented error kinds (see:
// https://docs.blowfish.xyz/v2023-03-08/reference/scan-transactions-solana)
mojom::BlowfishSolanaErrorKind ParseErrorKind(const std::string& error) {
  // ERROR_PROCESSING_INSTRUCTION_{0}:_{1}
  if (error.find("ERROR_PROCESSING_INSTRUCTION") == 0) {
    return mojom::BlowfishSolanaErrorKind::kErrorProcessingInstruction;
  }

  // "TRANSACTION_CONTAINS_A_DUPLICATE_INSTRUCTION_({0})_THAT_IS_NOT_ALLOWED"
  if (error.find("TRANSACTION_CONTAINS_A_DUPLICATE_INSTRUCTION_") == 0) {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionContainsADuplicateInstructionThatIsNotAllowed;
  }

  if (error == "ACCOUNT_DOES_NOT_HAVE_ENOUGH_SOL_TO_PERFORM_THE_OPERATION") {
    return mojom::BlowfishSolanaErrorKind::
        kAccountDoesNotHaveEnoughSolToPerformTheOperation;
  } else if (error == "ACCOUNT_DOES_NOT_SUPPORT_SPECIFIED_AUTHORITY_TYPE") {
    return mojom::BlowfishSolanaErrorKind::
        kAccountDoesNotSupportSpecifiedAuthorityType;
  } else if (error == "ACCOUNT_IN_USE") {
    return mojom::BlowfishSolanaErrorKind::kAccountInUse;
  } else if (error == "ACCOUNT_IS_FROZEN") {
    return mojom::BlowfishSolanaErrorKind::kAccountIsFrozen;
  } else if (error == "ACCOUNT_LOADED_TWICE") {
    return mojom::BlowfishSolanaErrorKind::kAccountLoadedTwice;
  } else if (error == "ACCOUNT_NOT_ASSOCIATED_WITH_THIS_MINT") {
    return mojom::BlowfishSolanaErrorKind::kAccountNotAssociatedWithThisMint;
  } else if (error ==
             "ADVANCING_STORED_NONCE_REQUIRES_A_POPULATED_RECENTBLOCKHASHES_"
             "SYSVAR") {
    return mojom::BlowfishSolanaErrorKind::
        kAdvancingStoredNonceRequiresAPopulatedRecentblockhashesSysvar;
  } else if (error == "ALREADY_IN_USE") {
    return mojom::BlowfishSolanaErrorKind::kAlreadyInUse;
  } else if (error == "AN_ACCOUNT_WITH_THE_SAME_ADDRESS_ALREADY_EXISTS") {
    return mojom::BlowfishSolanaErrorKind::
        kAnAccountWithTheSameAddressAlreadyExists;
  } else if (error ==
             "ATTEMPT_TO_DEBIT_AN_ACCOUNT_BUT_FOUND_NO_RECORD_OF_A_PRIOR_"
             "CREDIT") {
    return mojom::BlowfishSolanaErrorKind::
        kAttemptToDebitAnAccountButFoundNoRecordOfAPriorCredit;
  } else if (error == "ATTEMPT_TO_LOAD_A_PROGRAM_THAT_DOES_NOT_EXIST") {
    return mojom::BlowfishSolanaErrorKind::
        kAttemptToLoadAProgramThatDoesNotExist;
  } else if (error == "BAD_REQUEST") {
    return mojom::BlowfishSolanaErrorKind::kBadRequest;
  } else if (error == "BLOCKHASH_NOT_FOUND") {
    return mojom::BlowfishSolanaErrorKind::kBlockhashNotFound;
  } else if (error == "CANNOT_ALLOCATE_ACCOUNT_DATA_OF_THIS_LENGTH") {
    return mojom::BlowfishSolanaErrorKind::
        kCannotAllocateAccountDataOfThisLength;
  } else if (error == "CANNOT_ASSIGN_ACCOUNT_TO_THIS_PROGRAM_ID") {
    return mojom::BlowfishSolanaErrorKind::kCannotAssignAccountToThisProgramId;
  } else if (error == "FIXED_SUPPLY") {
    return mojom::BlowfishSolanaErrorKind::kFixedSupply;
  } else if (error == "INSTRUCTION_DOES_NOT_SUPPORT_NATIVE_TOKENS") {
    return mojom::BlowfishSolanaErrorKind::
        kInstructionDoesNotSupportNativeTokens;
  } else if (error == "INSTRUCTION_DOES_NOT_SUPPORT_NON-NATIVE_TOKENS") {
    return mojom::BlowfishSolanaErrorKind::
        kInstructionDoesNotSupportNonNativeTokens;
  } else if (error == "INSUFFICIENT_FUNDS") {
    return mojom::BlowfishSolanaErrorKind::kInsufficientFunds;
  } else if (error == "INSUFFICIENT_FUNDS_FOR_FEE") {
    return mojom::BlowfishSolanaErrorKind::kInsufficientFundsForFee;
  } else if (error == "INVALID_INSTRUCTION") {
    return mojom::BlowfishSolanaErrorKind::kInvalidInstruction;
  } else if (error == "INVALID_MINT") {
    return mojom::BlowfishSolanaErrorKind::kInvalidMint;
  } else if (error == "INVALID_NUMBER_OF_PROVIDED_SIGNERS") {
    return mojom::BlowfishSolanaErrorKind::kInvalidNumberOfProvidedSigners;
  } else if (error == "INVALID_NUMBER_OF_REQUIRED_SIGNERS") {
    return mojom::BlowfishSolanaErrorKind::kInvalidNumberOfRequiredSigners;
  } else if (error == "LAMPORT_BALANCE_BELOW_RENT-EXEMPT_THRESHOLD") {
    return mojom::BlowfishSolanaErrorKind::
        kLamportBalanceBelowRentExemptThreshold;
  } else if (error == "LENGTH_OF_REQUESTED_SEED_IS_TOO_LONG") {
    return mojom::BlowfishSolanaErrorKind::kLengthOfRequestedSeedIsTooLong;
  } else if (error == "LOADER_CALL_CHAIN_IS_TOO_DEEP") {
    return mojom::BlowfishSolanaErrorKind::kLoaderCallChainIsTooDeep;
  } else if (error ==
             "NON-NATIVE_ACCOUNT_CAN_ONLY_BE_CLOSED_IF_ITS_BALANCE_IS_ZERO") {
    return mojom::BlowfishSolanaErrorKind::
        kNonNativeAccountCanOnlyBeClosedIfItsBalanceIsZero;
  } else if (error == "OPERATION_OVERFLOWED") {
    return mojom::BlowfishSolanaErrorKind::kOperationOverflowed;
  } else if (error == "OWNER_DOES_NOT_MATCH") {
    return mojom::BlowfishSolanaErrorKind::kOwnerDoesNotMatch;
  } else if (error ==
             "PROVIDED_ADDRESS_DOES_NOT_MATCH_ADDRESSED_DERIVED_FROM_SEED") {
    return mojom::BlowfishSolanaErrorKind::
        kProvidedAddressDoesNotMatchAddressedDerivedFromSeed;
  } else if (error == "SIMULATION_FAILED") {
    return mojom::BlowfishSolanaErrorKind::kSimulationFailed;
  } else if (error == "SIMULATION_TIMED_OUT") {
    return mojom::BlowfishSolanaErrorKind::kSimulationTimedOut;
  } else if (error == "SPECIFIED_NONCE_DOES_NOT_MATCH_STORED_NONCE") {
    return mojom::BlowfishSolanaErrorKind::
        kSpecifiedNonceDoesNotMatchStoredNonce;
  } else if (error == "STATE_IS_INVALID_FOR_REQUESTED_OPERATION") {
    return mojom::BlowfishSolanaErrorKind::kStateIsInvalidForRequestedOperation;
  } else if (error == "STATE_IS_UNINITIALIZED") {
    return mojom::BlowfishSolanaErrorKind::kStateIsUninitialized;
  } else if (error == "STORED_NONCE_IS_STILL_IN_RECENT_BLOCKHASHES") {
    return mojom::BlowfishSolanaErrorKind::
        kStoredNonceIsStillInRecentBlockhashes;
  } else if (error ==
             "THE_PROVIDED_DECIMALS_VALUE_DIFFERENT_FROM_THE_MINT_DECIMALS") {
    return mojom::BlowfishSolanaErrorKind::
        kTheProvidedDecimalsValueDifferentFromTheMintDecimals;
  } else if (error == "THIS_ACCOUNT_MAY_NOT_BE_USED_TO_PAY_TRANSACTION_FEES") {
    return mojom::BlowfishSolanaErrorKind::
        kThisAccountMayNotBeUsedToPayTransactionFees;
  } else if (error ==
             "THIS_PROGRAM_MAY_NOT_BE_USED_FOR_EXECUTING_INSTRUCTIONS") {
    return mojom::BlowfishSolanaErrorKind::
        kThisProgramMayNotBeUsedForExecutingInstructions;
  } else if (error == "THIS_TOKEN_MINT_CANNOT_FREEZE_ACCOUNTS") {
    return mojom::BlowfishSolanaErrorKind::kThisTokenMintCannotFreezeAccounts;
  } else if (error == "THIS_TRANSACTION_HAS_ALREADY_BEEN_PROCESSED") {
    return mojom::BlowfishSolanaErrorKind::
        kThisTransactionHasAlreadyBeenProcessed;
  } else if (error == "TOO_MANY_TRANSACTIONS") {
    return mojom::BlowfishSolanaErrorKind::kTooManyTransactions;
  } else if (error ==
             "TRANSACTION_ADDRESS_TABLE_LOOKUP_USES_AN_INVALID_INDEX") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionAddressTableLookupUsesAnInvalidIndex;
  } else if (error == "TRANSACTION_CONTAINS_AN_INVALID_ACCOUNT_REFERENCE") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionContainsAnInvalidAccountReference;
  } else if (error == "TRANSACTION_DID_NOT_PASS_SIGNATURE_VERIFICATION") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionDidNotPassSignatureVerification;
  } else if (error ==
             "TRANSACTION_FAILED_TO_SANITIZE_ACCOUNTS_OFFSETS_CORRECTLY") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionFailedToSanitizeAccountsOffsetsCorrectly;
  } else if (error ==
             "TRANSACTION_LEAVES_AN_ACCOUNT_WITH_A_LOWER_BALANCE_THAN_RENT-"
             "EXEMPT_MINIMUM") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionLeavesAnAccountWithALowerBalanceThanRentExemptMinimum;
  } else if (error ==
             "TRANSACTION_LOADS_A_WRITABLE_ACCOUNT_THAT_CANNOT_BE_WRITTEN") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionLoadsAWritableAccountThatCannotBeWritten;
  } else if (error ==
             "TRANSACTION_LOADS_AN_ADDRESS_TABLE_ACCOUNT_THAT_DOESN'T_EXIST") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionLoadsAnAddressTableAccountThatDoesntExist;
  } else if (error ==
             "TRANSACTION_LOADS_AN_ADDRESS_TABLE_ACCOUNT_WITH_AN_INVALID_"
             "OWNER") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionLoadsAnAddressTableAccountWithAnInvalidOwner;
  } else if (error ==
             "TRANSACTION_LOADS_AN_ADDRESS_TABLE_ACCOUNT_WITH_INVALID_DATA") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionLoadsAnAddressTableAccountWithInvalidData;
  } else if (error == "TRANSACTION_LOCKED_TOO_MANY_ACCOUNTS") {
    return mojom::BlowfishSolanaErrorKind::kTransactionLockedTooManyAccounts;
  } else if (error ==
             "TRANSACTION_PROCESSING_LEFT_AN_ACCOUNT_WITH_AN_OUTSTANDING_"
             "BORROWED_REFERENCE") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionProcessingLeftAnAccountWithAnOutstandingBorrowedReference;
  } else if (error ==
             "TRANSACTION_REQUIRES_A_FEE_BUT_HAS_NO_SIGNATURE_PRESENT") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionRequiresAFeeButHasNoSignaturePresent;
  } else if (error == "TRANSACTION_VERSION_IS_UNSUPPORTED") {
    return mojom::BlowfishSolanaErrorKind::kTransactionVersionIsUnsupported;
  } else if (error ==
             "TRANSACTION_WOULD_EXCEED_ACCOUNT_DATA_LIMIT_WITHIN_THE_BLOCK") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionWouldExceedAccountDataLimitWithinTheBlock;
  } else if (error ==
             "TRANSACTION_WOULD_EXCEED_MAX_ACCOUNT_LIMIT_WITHIN_THE_BLOCK") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionWouldExceedMaxAccountLimitWithinTheBlock;
  } else if (error == "TRANSACTION_WOULD_EXCEED_MAX_BLOCK_COST_LIMIT") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionWouldExceedMaxBlockCostLimit;
  } else if (error == "TRANSACTION_WOULD_EXCEED_MAX_VOTE_COST_LIMIT") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionWouldExceedMaxVoteCostLimit;
  } else if (error == "TRANSACTION_WOULD_EXCEED_TOTAL_ACCOUNT_DATA_LIMIT") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionWouldExceedTotalAccountDataLimit;
  } else if (error ==
             "TRANSACTIONS_ARE_CURRENTLY_DISABLED_DUE_TO_CLUSTER_MAINTENANCE") {
    return mojom::BlowfishSolanaErrorKind::
        kTransactionsAreCurrentlyDisabledDueToClusterMaintenance;
  } else if (error == "UNKNOWN_ERROR") {
    return mojom::BlowfishSolanaErrorKind::kUnknownError;
  }

  return mojom::BlowfishSolanaErrorKind::kUnknownError;
}

mojom::BlowfishSolanaStateChangePtr ParseStateChange(const base::Value& value) {
  if (!value.is_dict()) {
    return nullptr;
  }

  auto state_change_value =
      simulation_responses::SolanaStateChange::FromValue(value.GetDict());
  if (!state_change_value) {
    return nullptr;
  }

  auto state_change = mojom::BlowfishSolanaStateChange::New();
  state_change->human_readable_diff = state_change_value->human_readable_diff;
  state_change->suggested_color =
      ParseSuggestedColor(state_change_value->suggested_color);

  if (auto raw_info = ParseStateChangeRawInfo(state_change_value->raw_info)) {
    state_change->raw_info = std::move(raw_info);
  } else {
    return nullptr;
  }

  return state_change;
}

}  // namespace

mojom::SolanaSimulationResponsePtr ParseSimulationResponse(
    const base::Value& json_value,
    const std::string& user_account) {
  // {
  //   "aggregated": {
  //     "action": "WARN",
  //     "warnings": [
  //       {
  //         "severity": "WARNING",
  //         "kind": "SUSPECTED_MALICIOUS",
  //         "message": "Domain found on blocklists maintained by: Blowfish.
  //         This website is very likely to be a scam."
  //       }
  //     ],
  //     "error": {
  //       "kind": "BAD_REQUEST",
  //       "humanReadableError": "User account supplied in request not found"
  //     },
  //     "expectedStateChanges": {
  //       "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT": [
  //         {
  //           "humanReadableDiff": "Receive 0.05657 SOL",
  //           "suggestedColor": "CREDIT",
  //           "rawInfo": {
  //             "kind": "SOL_TRANSFER",
  //             "data": {
  //               "asset": {
  //                 "symbol": "SOL",
  //                 "name": "Solana Native Token",
  //                 "decimals": "9",
  //                 "price": {
  //                   "source": "Coingecko",
  //                   "updatedAt": "1679331222",
  //                   "dollarValuePerToken": "0.2784"
  //                 },
  //                 "imageUrl": "https://sol.png"
  //               },
  //               "diff": {
  //                 "sign": "PLUS",
  //                 "digits": "500000"
  //               }
  //             }
  //           }
  //         }
  //       ]
  //     }
  //   }
  // }

  if (!json_value.is_dict()) {
    return nullptr;
  }

  auto simulation_response_value =
      simulation_responses::SolanaSimulationResponse::FromValue(
          json_value.GetDict());
  if (!simulation_response_value) {
    return nullptr;
  }

  auto simulation_response = mojom::SolanaSimulationResponse::New();
  simulation_response->action =
      ParseBlowfishActionKind(simulation_response_value->aggregated.action);
  simulation_response->warnings =
      ParseWarnings(simulation_response_value->aggregated.warnings);

  // Parse nullable field "error" of type SolanaError.
  if (simulation_response_value->aggregated.error.is_dict()) {
    const auto& error_value = simulation_responses::SolanaError::FromValue(
        simulation_response_value->aggregated.error.GetDict());
    if (!error_value) {
      return nullptr;
    }

    simulation_response->error = mojom::BlowfishSolanaError::New(
        ParseErrorKind(error_value->kind), error_value->human_readable_error);
  } else if (simulation_response_value->aggregated.error.is_none()) {
    simulation_response->error = nullptr;
  } else {
    return nullptr;
  }

  if (!simulation_response_value->aggregated.expected_state_changes.is_dict()) {
    return nullptr;
  }

  auto& expected_state_changes_value =
      simulation_response_value->aggregated.expected_state_changes.GetDict();

  auto* account_state_changes_value =
      expected_state_changes_value.FindList(user_account);
  if (!account_state_changes_value) {
    account_state_changes_value =
        expected_state_changes_value.FindList(base::ToLowerASCII(user_account));
    if (!account_state_changes_value) {
      return simulation_response;
    }
  }

  for (const auto& state_change_value : *account_state_changes_value) {
    if (auto state_change = ParseStateChange(state_change_value)) {
      simulation_response->expected_state_changes.push_back(
          std::move(state_change));
    } else {
      return nullptr;
    }
  }

  return simulation_response;
}

}  // namespace solana

std::optional<std::string> ParseSimulationErrorResponse(
    const base::Value& json_value) {
  if (!json_value.is_dict()) {
    return std::nullopt;
  }

  auto error_response =
      simulation_responses::HTTPError::FromValue(json_value.GetDict());
  if (!error_response) {
    return std::nullopt;
  }

  return error_response->error;
}

}  // namespace brave_wallet
