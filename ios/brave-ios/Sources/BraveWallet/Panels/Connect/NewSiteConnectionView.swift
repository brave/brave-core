// Copyright 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShared
import BraveUI
import DesignSystem
import Strings
import SwiftUI

/// A view to display to a user to allow them to setup a connection to a dApp for the first time.
public struct NewSiteConnectionView: View {
  @ObservedObject var keyringStore: KeyringStore
  var origin: URLOrigin
  var accounts: [String]
  var coin: BraveWallet.CoinType
  var onConnect: (_ addresses: [String]) -> Void
  var onDismiss: () -> Void

  public init(
    origin: URLOrigin,
    accounts: [String],
    coin: BraveWallet.CoinType,
    keyringStore: KeyringStore,
    onConnect: @escaping (_ addresses: [String]) -> Void,
    onDismiss: @escaping () -> Void
  ) {
    self.origin = origin
    self.accounts = accounts
    self.coin = coin
    self.keyringStore = keyringStore
    self.onConnect = onConnect
    self.onDismiss = onDismiss
  }

  @ScaledMetric private var faviconSize = 48
  private let maxFaviconSize: CGFloat = 96
  @State private var selectedAccounts: Set<BraveWallet.AccountInfo.ID> = []
  @State private var isConfirmationViewVisible: Bool = false

  /// The origin whose `Next` button has been visible long enough to accept a
  /// tap, so a tap aimed elsewhere cannot advance a prompt that was just drawn.
  @State private var nextEnabledOrigin: String?
  /// Whether the pushed confirmation screen has been visible long enough for
  /// `Confirm` to accept a tap. Re-armed every time that screen appears.
  @State private var isConfirmDelayed: Bool = true

  private var originId: String {
    origin.url?.absoluteString ?? ""
  }

  private var isNextDelayed: Bool {
    nextEnabledOrigin != originId
  }

  private var accountInfos: [BraveWallet.AccountInfo] {
    let allAccounts = keyringStore.allAccounts.filter { $0.coin == coin }
    return allAccounts.filter {
      guard let dAppPermissionId = $0.dAppPermissionId
      else { return false }
      return self.accounts.contains(dAppPermissionId)
    }
  }

  @ViewBuilder private func originAndFavicon(urlOrigin: URLOrigin) -> some View {
    urlOrigin.url.map { url in
      FaviconReader(url: url) { image in
        if let image = image {
          Image(uiImage: image)
            .resizable()
            .scaledToFit()
            .background(Color(braveSystemName: .neutral20))
            .clipShape(RoundedRectangle(cornerRadius: 4, style: .continuous))
        } else {
          ProgressView()
        }
      }
      .frame(width: min(faviconSize, maxFaviconSize), height: min(faviconSize, maxFaviconSize))
    }
    Text(urlOrigin: urlOrigin)
      .font(.subheadline)
      .foregroundColor(Color(braveSystemName: .textPrimary))
      .multilineTextAlignment(.center)
  }

  private var headerView: some View {
    VStack(spacing: 8) {
      originAndFavicon(urlOrigin: origin)
        .accessibilityElement(children: .combine)
      Text(Strings.Wallet.newSiteConnectMessage)
        .font(.headline)
        .foregroundColor(Color(braveSystemName: .textPrimary))
        .multilineTextAlignment(.center)
    }
    .frame(maxWidth: .infinity)
  }

  private var cautionFooterView: some View {
    Text(Strings.Wallet.newSiteConnectFooter)
      .frame(maxWidth: .infinity)
      .padding(.top)
      .foregroundColor(Color(braveSystemName: .textPrimary))
      .multilineTextAlignment(.center)
  }

  public var body: some View {
    NavigationStack {
      List {
        Section {
          headerView
        }
        .listRowBackground(Color.clear)
        Section {
          ForEach(accountInfos) { account in
            Button {
              switch coin {
              case .eth:
                if selectedAccounts.contains(account.id) {
                  selectedAccounts.remove(account.id)
                } else {
                  selectedAccounts.insert(account.id)
                }
              case .sol, .ada:
                // only allow selecting one Solana/Cardano account at a time
                selectedAccounts = .init(arrayLiteral: account.id)
              default:
                break  // not supported
              }
            } label: {
              HStack {
                AddressView(address: account.address) {
                  AccountView(
                    address: account.address,
                    seed: account.blockieSeed,
                    name: account.name
                  )
                }
                Spacer()
                Group {
                  if selectedAccounts.contains(account.id) {
                    Image(braveSystemName: "leo.check.circle-filled")
                      .foregroundColor(Color(braveSystemName: .systemfeedbackSuccessText))
                  } else {
                    Image(systemName: "circle")
                      .foregroundColor(Color(braveSystemName: .neutral30))
                  }
                }
                .imageScale(.large)
                .transition(.opacity)
              }
            }
          }
        } header: {
          WalletListHeaderView(title: Text(Strings.Wallet.accountsPageTitle))
        } footer: {
          cautionFooterView
        }
        Section {
          Button {
            guard !isNextDelayed else { return }
            isConfirmationViewVisible = true
          } label: {
            Text(Strings.Wallet.next)
          }
          .buttonStyle(.filled)
          .controlSize(.large)
          .disabled(selectedAccounts.isEmpty || isNextDelayed)
          .animation(.default, value: selectedAccounts.isEmpty)
          .frame(maxWidth: .infinity)
        }
        .listRowBackground(Color.clear)
      }
      .listStyle(InsetGroupedListStyle())
      .navigationDestination(
        isPresented: $isConfirmationViewVisible,
        destination: {
          confirmationView
        }
      )
      .navigationBarTitleDisplayMode(.inline)
      .navigationTitle(Strings.Wallet.newSiteConnectScreenTitle)
      .toolbar {
        ToolbarItemGroup(placement: .cancellationAction) {
          Button {
            onDismiss()
          } label: {
            Text(Strings.cancelButtonTitle)
              .foregroundColor(Color(braveSystemName: .textInteractive))
          }
        }
      }
    }
    .onAppear {
      if accounts.contains(keyringStore.selectedAccount.address),
        keyringStore.selectedAccount.coin == coin
      {
        // currently selected account exists in permissions request, select it
        selectedAccounts.insert(keyringStore.selectedAccount.id)
      } else {  // Need to fetch selected account for coin
        Task { @MainActor in
          if let selectedAccount = await keyringStore.selectedDappAccount(for: coin) {
            if accounts.contains(selectedAccount.address) {
              // currently selected account exists in permissions request, select it
              selectedAccounts.insert(selectedAccount.id)
            } else if let firstAccount = accounts.first {
              // else select the first account by default
              selectedAccounts.insert(firstAccount)
            }
          }
        }
      }
    }
    .task(id: originId) {
      let originId = originId
      try? await Task.sleep(for: WalletConstants.confirmationDisabledDelay)
      guard !Task.isCancelled else { return }
      nextEnabledOrigin = originId
    }
  }

  private var accountsAddressesToConfirm: String {
    accountInfos
      .filter { selectedAccounts.contains($0.id) }
      .map(\.address.truncatedAddress)
      .joined(separator: ", ")
  }

  @ViewBuilder private var confirmationView: some View {
    List {
      Section {
        VStack(spacing: 8) {
          headerView
          Text(accountsAddressesToConfirm)
            .multilineTextAlignment(.center)
            .font(.footnote)
            .foregroundColor(Color(braveSystemName: .textPrimary))
        }
      }
      .listRowBackground(Color.clear)
      Section {
        HStack(spacing: 12) {
          Image(braveSystemName: "leo.check.circle-filled")
            .imageScale(.large)
          Text(Strings.Wallet.newSiteConnectConfirmationMessage)
            .multilineTextAlignment(.leading)
        }
        .foregroundColor(Color(braveSystemName: .textPrimary))
        .frame(maxWidth: .infinity)
        .accessibilityElement(children: .combine)
      } footer: {
        cautionFooterView
      }
      .listRowBackground(Color.clear)
      Section {
        Button {
          guard !isConfirmDelayed else { return }
          let accounts =
            accountInfos
            .filter { selectedAccounts.contains($0.id) }
            .compactMap(\.dAppPermissionId)
          onConnect(accounts)
        } label: {
          Text(Strings.Wallet.confirm)
        }
        .buttonStyle(.filled)
        .controlSize(.large)
        .frame(maxWidth: .infinity)
        .disabled(isConfirmDelayed)
      }
      .listRowBackground(Color.clear)
    }
    .listStyle(InsetGroupedListStyle())
    .navigationTitle(Strings.Wallet.newSiteConnectScreenTitle)
    .navigationBarTitleDisplayMode(.inline)
    .task {
      isConfirmDelayed = true
      try? await Task.sleep(for: WalletConstants.confirmationDisabledDelay)
      guard !Task.isCancelled else { return }
      isConfirmDelayed = false
    }
  }
}

#if DEBUG
struct NewSiteConnectionView_Previews: PreviewProvider {
  static var previews: some View {
    NewSiteConnectionView(
      origin: .init(url: URL(string: "https://app.uniswap.org")!),
      accounts: [BraveWallet.AccountInfo.previewAccount.address],
      coin: .eth,
      keyringStore: .previewStoreWithWalletCreated,
      onConnect: { _ in },
      onDismiss: {}
    )
  }
}
#endif
