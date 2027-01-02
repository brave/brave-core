// Copyright 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import DesignSystem
import Strings
import SwiftUI

struct AddSuggestedTokenView: View {
  var token: BraveWallet.BlockchainToken
  var dappOriginInfo: BraveWallet.DappOriginInfo
  var cryptoStore: CryptoStore
  var onDismiss: () -> Void

  @Environment(\.sizeCategory) private var sizeCategory
  @Environment(\.openURL) private var openWalletURL

  /// The suggestion whose add button has been visible long enough to accept a
  /// tap. Nil until the delay elapses, and stale as soon as a new suggestion is
  /// shown, so a tap aimed elsewhere cannot approve a prompt that was just
  /// drawn.
  @State private var addEnabledSuggestionId: String?

  private var suggestionId: String {
    "\(dappOriginInfo.originSpec):\(token.contractAddress)"
  }

  private var isAddDelayed: Bool {
    addEnabledSuggestionId != suggestionId
  }

  private var tokenNetwork: BraveWallet.NetworkInfo? {
    cryptoStore.networkStore.allChains.first(where: { $0.chainId == token.chainId })
  }

  var body: some View {
    ScrollView(.vertical) {
      VStack(spacing: 22) {
        VStack(spacing: 8) {
          Text(Strings.Wallet.addSuggestedTokenSubtitle)
            .font(.headline)
            .foregroundColor(Color(braveSystemName: .textPrimary))
          Text(dappOriginInfo: dappOriginInfo)
            .font(.footnote)
            .foregroundColor(Color(braveSystemName: .textPrimary))
        }
        .padding(.top)
        VStack {
          VStack {
            AssetIconView(
              token: token,
              network: tokenNetwork ?? cryptoStore.networkStore.defaultSelectedChain,
              length: 64
            )
            Text(token.symbol)
              .font(.headline)
              .foregroundColor(Color(braveSystemName: .textPrimary))
          }
          .accessibilityElement(children: .combine)
          Button {
            if let tokenNetwork = tokenNetwork,
              let baseURL = tokenNetwork.blockExplorerUrls.first.map(URL.init(string:)),
              let url = baseURL?.appendingPathComponent("token/\(token.contractAddress)")
            {
              openWalletURL(url)
            }
          } label: {
            HStack {
              Text(token.contractAddress.truncatedAddress)
              Image(systemName: "arrow.up.forward.square")
            }
            .font(.subheadline)
            .foregroundColor(Color(braveSystemName: .textInteractive))
          }
          .accessibilityLabel(Strings.Wallet.contractAddressAccessibilityLabel)
          .accessibilityValue(token.contractAddress.truncatedAddress)
        }
        actionButtonContainer
          .opacity(sizeCategory.isAccessibilityCategory ? 0 : 1)
          .accessibility(hidden: sizeCategory.isAccessibilityCategory)
          .padding(.top, 20)
      }
      .frame(maxWidth: .infinity)
      .padding()
    }
    .background(Color(.systemGroupedBackground).ignoresSafeArea())
    .navigationTitle(Strings.Wallet.addSuggestedTokenTitle)
    .navigationBarTitleDisplayMode(.inline)
    .overlay(
      Group {
        if sizeCategory.isAccessibilityCategory {
          actionButtonContainer
            .frame(maxWidth: .infinity)
            .padding(.top)
            .background(
              LinearGradient(
                stops: [
                  .init(color: Color(.systemGroupedBackground).opacity(0), location: 0),
                  .init(color: Color(.systemGroupedBackground).opacity(1), location: 0.05),
                  .init(color: Color(.systemGroupedBackground).opacity(1), location: 1),
                ],
                startPoint: .top,
                endPoint: .bottom
              )
              .ignoresSafeArea()
              .allowsHitTesting(false)
            )
        }
      },
      alignment: .bottom
    )
    .task(id: suggestionId) {
      let suggestionId = suggestionId
      try? await Task.sleep(for: WalletConstants.confirmationDisabledDelay)
      guard !Task.isCancelled else { return }
      addEnabledSuggestionId = suggestionId
    }
  }

  @ViewBuilder private var actionButtonContainer: some View {
    if sizeCategory.isAccessibilityCategory {
      VStack {
        actionButtons
      }
    } else {
      HStack {
        actionButtons
      }
    }
  }

  @ViewBuilder private var actionButtons: some View {
    Button {  // cancel
      cryptoStore.handleWebpageRequestResponse(
        .addSuggestedToken(approved: false, token: token)
      )
      onDismiss()
    } label: {
      HStack {
        Image(braveSystemName: "leo.close")
        Text(Strings.cancelButtonTitle)
      }
    }
    .buttonStyle(.outline)
    .controlSize(.large)
    Button {  // approve
      guard !isAddDelayed else { return }
      cryptoStore.handleWebpageRequestResponse(
        .addSuggestedToken(approved: true, token: token)
      )
      onDismiss()
    } label: {
      HStack {
        Image(braveSystemName: "leo.check.circle-filled")
        Text(Strings.Wallet.add)
          .multilineTextAlignment(.center)
      }
    }
    .buttonStyle(.filled)
    .controlSize(.large)
    .disabled(isAddDelayed)
  }
}

#if DEBUG
struct AddSuggestedTokenView_Previews: PreviewProvider {
  static var previews: some View {
    AddSuggestedTokenView(
      token: .previewToken,
      dappOriginInfo: .init(
        originSpec: "https://app.uniswap.org",
        eTldPlusOne: "uniswap.org"
      ),
      cryptoStore: .previewStore,
      onDismiss: {}
    )
  }
}
#endif
