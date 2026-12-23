/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Schema for Meld responses.
dictionary Logos {
  DOMString darkShort;
  DOMString lightShort;
};

dictionary Country {
  required DOMString countryCode;
  DOMString name;
};

dictionary CountriesResponse {
  required sequence<Country> countries;
};

dictionary CryptoCurrency {
  required DOMString currencyCode;
  required DOMString name;
  required DOMString chainCode;
  DOMString chainId;
  DOMString contract;
  required DOMString symbol;
};

dictionary CryptoCurrenciesResponse {
  required sequence<CryptoCurrency> currencies;
};

dictionary FiatCurrency {
  required DOMString currencyCode;
  DOMString name;
  DOMString symbol;
};

dictionary FiatCurrenciesResponse {
  required sequence<FiatCurrency> currencies;
};

dictionary PaymentMethodLogo {
  DOMString dark;
  DOMString light;
};

dictionary PaymentMethod {
  required DOMString method;
  DOMString name;
  DOMString type;
  PaymentMethodLogo logo;
};

dictionary CryptoQuote {
  DOMString transactionType;
  DOMString sourceAmount;
  DOMString sourceAmountWithoutFees;
  DOMString fiatAmountWithoutFees;
  DOMString destinationAmountWithoutFees;
  DOMString sourceCurrencyCode;
  DOMString countryCode;
  DOMString totalFee;
  DOMString networkFee;
  DOMString transactionFee;
  DOMString destinationAmount;
  DOMString destinationCurrencyCode;
  DOMString exchangeRate;
  DOMString paymentMethodType;
  DOMString customerScore;
  DOMString serviceProvider;
};

dictionary CryptoQuoteResponse {
  sequence<CryptoQuote> quotes;
  DOMString message;
  DOMString error;
};

dictionary PartnerCapability {
  required DOMString category;
  DOMString status;
};

dictionary ServiceProvider {
  required DOMString serviceProvider;
  DOMString name;
  required DOMString status;
  required sequence<DOMString> categories;
  sequence<PartnerCapability> capabilities;
  DOMString url;
  Logos logo;
};

dictionary MeldError {
  DOMString code;
  DOMString message;
  sequence<DOMString> errors;
  DOMString requestId;
  DOMString timestamp;
};

dictionary CryptoWidgetResult {
  required DOMString id;
  DOMString externalSessionId;
  DOMString externalCustomerId;
  required DOMString customerId;
  required DOMString widgetUrl;
  required DOMString token;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
interface MeldIntegrationResponses {};

partial interface Browser {
  static attribute MeldIntegrationResponses meldIntegrationResponses;
};
