// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Re-exported through settings.ts, like upstream's own list, so that the
// settings tests only import from chrome://settings/settings.js and can fake
// Brave's browser proxies with `setInstance()`.

export {BraveAdblockBrowserProxyImpl, ErrorCode as BraveAdblockErrorCode, Scriptlet} from '../default_brave_shields_page/brave_adblock_browser_proxy.js';
export type {BraveAdblockBrowserProxy, FilterList, SubscriptionInfo} from '../default_brave_shields_page/brave_adblock_browser_proxy.js';
export {DefaultBraveShieldsBrowserProxyImpl} from '../default_brave_shields_page/default_brave_shields_browser_proxy.js';
export type {ContactInfo, DefaultBraveShieldsBrowserProxy} from '../default_brave_shields_page/default_brave_shields_browser_proxy.js';
export {BraveDataCollectionBrowserProxyImpl} from '../brave_data_collection_page/brave_data_collection_browser_proxy.js';
export type {BraveDataCollectionBrowserProxy} from '../brave_data_collection_page/brave_data_collection_browser_proxy.js';
export {BraveDefaultExtensionsBrowserProxyImpl} from '../brave_default_extensions_page/brave_default_extensions_browser_proxy.js';
export type {BraveDefaultExtensionsBrowserProxy, ExtensionV2} from '../brave_default_extensions_page/brave_default_extensions_browser_proxy.js';
export {BraveNewTabBrowserProxyImpl} from '../brave_new_tab_page/brave_new_tab_browser_proxy.js';
export type {BraveNewTabBrowserProxy, NewTabOption} from '../brave_new_tab_page/brave_new_tab_browser_proxy.js';
export {BravePrivacyBrowserProxyImpl} from '../brave_privacy_page/brave_privacy_page_browser_proxy.js';
export type {BravePrivacyBrowserProxy} from '../brave_privacy_page/brave_privacy_page_browser_proxy.js';
export {BraveSearchEnginesPageBrowserProxyImpl} from '../brave_search_engines_page/brave_search_engines_page_browser_proxy.js';
export type {BraveSearchEnginesPageBrowserProxy} from '../brave_search_engines_page/brave_search_engines_page_browser_proxy.js';
export {BraveSyncBrowserProxy} from '../brave_sync_page/brave_sync_browser_proxy.js';
export type {BraveDeviceInfo, BraveSyncStatus} from '../brave_sync_page/brave_sync_browser_proxy.js';

// <if expr="enable_ai_chat">
export {BraveLeoAssistantBrowserProxyImpl, OperationResult, PremiumStatus} from '../brave_leo_assistant_page/brave_leo_assistant_browser_proxy.js';
export type {BraveLeoAssistantBrowserProxy} from '../brave_leo_assistant_page/brave_leo_assistant_browser_proxy.js';
// </if>

// <if expr="enable_tor">
export {BraveTorBrowserProxyImpl} from '../brave_tor_page/brave_tor_browser_proxy.js';
export type {BraveTorBrowserProxy, BridgesCaptcha, BridgesCaptchaResponse, BridgesConfig} from '../brave_tor_page/brave_tor_browser_proxy.js';
// </if>

// <if expr="enable_brave_wallet">
export {BraveWalletBrowserProxyImpl} from '../brave_wallet_page/brave_wallet_browser_proxy.js';
export type {BraveWalletBrowserProxy, CardanoProvider, Currency, NetworkInfo, NetworksList, Option, SolanaProvider} from '../brave_wallet_page/brave_wallet_browser_proxy.js';
export {BraveWeb3DomainsBrowserProxyImpl} from '../brave_web3_domains_page/brave_web3_domains_browser_proxy.js';
export type {BraveWeb3DomainsBrowserProxy} from '../brave_web3_domains_page/brave_web3_domains_browser_proxy.js';
// </if>

// <if expr="enable_brave_vpn_wireguard">
export {BraveVPNBrowserProxyImpl} from '../brave_system_page/brave_vpn_browser_proxy.js';
export type {BraveVPNBrowserProxy} from '../brave_system_page/brave_vpn_browser_proxy.js';
// </if>
