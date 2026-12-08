/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/content/browser/order_fetcher.h"

#include <optional>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "brave/components/brave_ads/content/browser/order_fetch_helper.h"
#include "brave/components/brave_ads/content/browser/order_fetcher_feature.h"
#include "brave/components/brave_ads/content/browser/order_patterns_mojom_util.h"
#include "brave/components/brave_ads/content/common/mojom/order_extractor.mojom.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "components/autofill/core/common/credit_card_number_validation.h"
#include "content/public/browser/web_contents.h"
#include "third_party/re2/src/re2/re2.h"

namespace brave_ads {

namespace {

// Resets the extracted order field if it exceeds the maximum allowed length.
void ResetExtractedOrderFieldIfExceedsMaxLength(
    std::optional<std::string>& extracted_order_field) {
  if (extracted_order_field &&
      extracted_order_field->size() >
          base::saturated_cast<size_t>(kMaxExtractedOrderFieldLength.Get())) {
    extracted_order_field.reset();
  }
}

// Validates the extracted order information against the provided patterns and
// applies additional security checks before invoking the callback.
void ValidateExtractedOrderAndRunCallback(
    std::optional<std::string> id_validation_pattern,
    FetchOrderCallback callback,
    bool should_extract_id,
    bool should_extract_value,
    mojom::ExtractedOrderInfoPtr mojom_extracted_order) {
  CHECK(mojom_extracted_order);

  // The renderer is not trusted to honor what was actually requested, so an
  // unrequested field is discarded here regardless of what it returned.
  if (!should_extract_id) {
    mojom_extracted_order->id.reset();
  }
  if (!should_extract_value) {
    mojom_extracted_order->value.reset();
    mojom_extracted_order->currency.reset();
  }

  ResetExtractedOrderFieldIfExceedsMaxLength(mojom_extracted_order->id);
  ResetExtractedOrderFieldIfExceedsMaxLength(mojom_extracted_order->value);
  ResetExtractedOrderFieldIfExceedsMaxLength(mojom_extracted_order->currency);

  if (mojom_extracted_order->id) {
    if (!id_validation_pattern) {
      // No applicable pattern means the order ID can't be properly checked,
      // so it isn't safe to trust what the renderer claims it is.
      mojom_extracted_order->id.reset();
    } else {
      const re2::RE2 regex(*id_validation_pattern, re2::RE2::Quiet);
      if (!regex.ok() ||
          !re2::RE2::FullMatch(*mojom_extracted_order->id, regex)) {
        // ID does not match the validation pattern, so discard it.
        mojom_extracted_order->id.reset();
      }
    }
  }

  if (mojom_extracted_order->id &&
      autofill::IsValidCreditCardNumber(
          base::UTF8ToUTF16(*mojom_extracted_order->id))) {
    // ID looks like a credit card number, which is sensitive, so discard it.
    mojom_extracted_order->id.reset();
  }

  if (mojom_extracted_order->value) {
    const re2::RE2 value_regex(kOrderValueValidationPattern.Get(),
                               re2::RE2::Quiet);
    if (!value_regex.ok() ||
        !re2::RE2::FullMatch(*mojom_extracted_order->value, value_regex) ||
        autofill::IsValidCreditCardNumber(
            base::UTF8ToUTF16(*mojom_extracted_order->value))) {
      // Order value does not match the validation pattern or looks like a
      // credit card number, so discard it.
      mojom_extracted_order->value.reset();
      mojom_extracted_order->currency.reset();
    }
  } else {
    // If the order value is missing, the order currency is meaningless, so
    // discard it.
    mojom_extracted_order->currency.reset();
  }

  if (mojom_extracted_order->currency) {
    // The order value itself is still meaningful without a well-formed
    // currency.
    const re2::RE2 currency_regex(kCurrencyCodeValidationPattern.Get(),
                                  re2::RE2::Quiet);
    if (!currency_regex.ok() ||
        !re2::RE2::FullMatch(*mojom_extracted_order->currency,
                             currency_regex)) {
      mojom_extracted_order->currency.reset();
    }
  }

  std::move(callback).Run(should_extract_id, should_extract_value,
                          std::move(mojom_extracted_order));
}

}  // namespace

OrderFetcher::OrderFetcher(content::WebContents& web_contents)
    : web_contents_(web_contents) {}

OrderFetcher::~OrderFetcher() = default;

void OrderFetcher::FetchOrder(
    const mojom::OrderExtractionPatternsInfo& mojom_patterns,
    FetchOrderCallback callback) {
  // Replacing the previous helper, if any, destroys its mojo remote and
  // timer, abandoning the previous fetch before it can invoke `callback`.
  order_fetch_helper_ = std::make_unique<OrderFetchHelper>();

  order_fetch_helper_->FetchOrder(
      *web_contents_->GetPrimaryMainFrame(),
      ToMojomOrderPatterns(mojom_patterns), kFetchOrderTimeout.Get(),
      base::BindOnce(&ValidateExtractedOrderAndRunCallback,
                     mojom_patterns.id ? mojom_patterns.id->validation_pattern
                                       : std::nullopt,
                     std::move(callback), mojom_patterns.should_extract_id,
                     mojom_patterns.should_extract_value));
}

}  // namespace brave_ads
