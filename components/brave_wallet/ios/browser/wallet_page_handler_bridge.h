// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_IOS_BROWSER_WALLET_PAGE_HANDLER_BRIDGE_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_IOS_BROWSER_WALLET_PAGE_HANDLER_BRIDGE_H_

#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// Browser-side handler for general Brave Wallet UI functions
///
/// This is an Obj-C bridge for the PageHandler mojom
/// interface (see brave_wallet.mojom) and only bridges methods that will be
/// called in iOS/mobile
NS_SWIFT_NAME(WalletPageHandler)
@protocol WalletPageHandlerBridge
@required

/// Handle when the user creates a new unapproved tx
- (void)showApprovePanelUI;
/// Handle when the user taps "Back up now" to back up wallet
- (void)showWalletBackupUI;
/// Handle when the user double taps the lock screen to unlock wallet
- (void)unlockWalletUI;
/// Handle when the user taps either create a new wallet or restore wallet to
/// enter onboarding flow
- (void)showOnboarding:(BOOL)isNewWallet;
/// Handle when the user makes interation in Wallet WebUI will require to open
/// Wallet WebUI in a new tab
- (void)openWalletHome;
/// Handle when the user wants to scan a QR code
- (void)scanAddressQRCode:(void (^)(NSString* address))completion;
/// Handle external link the user taps from wallet webui
- (void)openTab:(NSURL*)url;
/// Open a block explorer link so the load is cross-site to the explorer
- (void)openBlockExplorerURL:(NSURL*)url;

@end

NS_ASSUME_NONNULL_END

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_IOS_BROWSER_WALLET_PAGE_HANDLER_BRIDGE_H_
