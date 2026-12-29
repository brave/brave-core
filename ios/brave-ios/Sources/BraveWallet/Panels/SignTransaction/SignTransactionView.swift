// Copyright 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import DesignSystem
import SwiftUI

struct SignTransactionRequestItem: Identifiable, Equatable {
  enum Request: Equatable {
    case solana(BraveWallet.SignSolTransactionsRequest)
    case cardano(BraveWallet.SignCardanoTransactionRequest)
  }

  let request: Request
  let account: BraveWallet.AccountInfo

  var id: Int32 {
    switch request {
    case .solana(let request):
      return request.id
    case .cardano(let request):
      return request.id
    }
  }
}

/// Structured tx details produced by `FormatCardanoTxDetails`
/// (`brave/components/brave_wallet/browser/cardano/cardano_dapp_utils.cc`) and
/// serialized as JSON into `SignCardanoTransactionRequest.details_json`.
private struct CardanoTxDetails: Decodable {
  struct Token: Decodable {
    let tokenId: String
    let value: String
  }

  struct Utxo: Decodable {
    let txHash: String
    let index: String
    let value: String?
    let tokens: [Token]?
    let address: String?
  }

  struct Output: Decodable {
    let address: String
    let value: String
    let tokens: [Token]
  }

  struct Withdrawal: Decodable {
    let address: String
    let value: String
  }

  let inputs: [Utxo]?
  let outputs: [Output]?
  let mint: [Token]?
  let withdrawals: [Withdrawal]?
  let scriptDataHash: String?
  let collateral: [Utxo]?
  let collateralReturn: Output?
  let totalCollateral: String?
}

struct SignTransactionView: View {
  @ObservedObject var networkStore: NetworkStore

  var requests: [SignTransactionRequestItem]
  var cryptoStore: CryptoStore
  var onDismiss: () -> Void

  @State private var txIndex: Int = 0
  @State private var showWarning: Bool = true
  @Environment(\.sizeCategory) private var sizeCategory
  @Environment(\.colorScheme) private var colorScheme
  @ScaledMetric private var blockieSize = 54
  private let maxBlockieSize: CGFloat = 108

  private enum ViewMode: Int {
    case transaction
    case details
  }

  @State private var viewMode: ViewMode = .details

  /// The request whose sign button has been visible long enough to accept a
  /// tap. Nil until the delay elapses, and stale as soon as a new request is
  /// shown, so a tap aimed elsewhere cannot approve a request that was just
  /// drawn.
  @State private var signEnabledRequestId: Int32?

  private var isSignDelayed: Bool {
    signEnabledRequestId != currentRequestId
  }

  /// Dismissing the warning swaps `Continue` for `Sign` in place, so the step
  /// is part of the key to make `Sign` wait out its own delay.
  private var signDelayKey: String {
    "\(currentRequestId)-\(showWarning)"
  }

  init(
    networkStore: NetworkStore,
    requests: [SignTransactionRequestItem],
    cryptoStore: CryptoStore,
    onDismiss: @escaping () -> Void
  ) {
    self.networkStore = networkStore
    self.requests = requests
    self.cryptoStore = cryptoStore
    self.onDismiss = onDismiss
  }

  var navigationTitle: String {
    switch currentRequest.request {
    case .solana(let request):
      return request.txDatas.count > 1
        ? Strings.Wallet.signAllTransactionsTitle : Strings.Wallet.signTransactionTitle
    case .cardano:
      return Strings.Wallet.signTransactionTitle
    }
  }

  private var currentRequest: SignTransactionRequestItem {
    requests[txIndex]
  }

  private var network: BraveWallet.NetworkInfo? {
    switch currentRequest.request {
    case .solana(let request):
      return networkStore.allChains.first(
        where: { $0.chainId == request.chainId.chainId }
      )
    case .cardano(let request):
      return networkStore.allChains.first(
        where: { $0.chainId == request.chainId.chainId }
      )
    }
  }

  private func instructionsDisplayString() -> String {
    switch currentRequest.request {
    case .solana(let request):
      return request.txDatas
        .map { $0.instructions }
        .map { instructionsForOneTx in
          instructionsForOneTx
            .map { TransactionParser.parseSolanaInstruction($0).toString }
            .joined(separator: "\n\n====\n\n")  // separator between each instruction
        }
        .joined(separator: "\n\n\n\n")  // separator between each transaction
    case .cardano(let request):
      return Self.cardanoTxDetailsDisplayString(
        from: request.detailsJson
      )
    }
  }

  private static func cardanoUtxoDisplayString(
    _ utxo: CardanoTxDetails.Utxo,
    label: String
  ) -> String {
    var details: [String] = []
    details.append("\(label):\n\(utxo.txHash):\(utxo.index)")
    details.append("\(Strings.Wallet.valueLabel):\n\(utxo.value ?? "N/A")")

    // Add tokens if present
    for token in utxo.tokens ?? [] {
      details.append(
        "\(Strings.Wallet.signCardanoTxRequestDetailsTokenLabel):\n\(token.tokenId):\(token.value)"
      )
    }

    details.append(
      "\(Strings.Wallet.signCardanoTxRequestDetailsAddressLabel):\n\(utxo.address ?? "N/A")"
    )

    return details.joined(separator: "\n\n")
  }

  private static func cardanoOutputDisplayString(
    _ output: CardanoTxDetails.Output
  ) -> String {
    var details: [String] = []
    details.append(
      "\(Strings.Wallet.signCardanoTxRequestDetailsAddressLabel):\n\(output.address)"
    )
    details.append("\(Strings.Wallet.valueLabel):\n\(output.value)")

    for token in output.tokens {
      details.append(
        "\(Strings.Wallet.signCardanoTxRequestDetailsTokenLabel):\n\(token.tokenId):\(token.value)"
      )
    }

    return details.joined(separator: "\n\n")
  }

  private static func cardanoTxDetailsDisplayString(from details: String) -> String {
    guard let data = details.data(using: .utf8),
      let txDetails = try? JSONDecoder().decode(CardanoTxDetails.self, from: data)
    else {
      return details
    }

    var sections: [String] = []

    if let inputs = txDetails.inputs, !inputs.isEmpty {
      let inputDetails =
        inputs
        .map { cardanoUtxoDisplayString($0, label: Strings.Wallet.inputLabel) }
        .joined(separator: "\n\n====\n\n")  // separator between each input
      sections.append("==\(Strings.Wallet.inputLabel)==\n\n\(inputDetails)")
    }

    if let outputs = txDetails.outputs, !outputs.isEmpty {
      let outputDetails =
        outputs
        .map { cardanoOutputDisplayString($0) }
        .joined(separator: "\n\n====\n\n")  // separator between each output
      sections.append("==\(Strings.Wallet.outputLabel)==\n\n\(outputDetails)")
    }

    if let mint = txDetails.mint, !mint.isEmpty {
      let mintDetails =
        mint
        .map {
          "\(Strings.Wallet.signCardanoTxRequestDetailsTokenLabel):\n\($0.tokenId):\($0.value)"
        }
        .joined(separator: "\n\n====\n\n")  // separator between each minted token
      sections.append(
        "==\(Strings.Wallet.signCardanoTxRequestDetailsMintLabel)==\n\n\(mintDetails)"
      )
    }

    if let withdrawals = txDetails.withdrawals, !withdrawals.isEmpty {
      let withdrawalDetails =
        withdrawals
        .map { withdrawal in
          [
            "\(Strings.Wallet.signCardanoTxRequestDetailsAddressLabel):\n\(withdrawal.address)",
            "\(Strings.Wallet.valueLabel):\n\(withdrawal.value)",
          ].joined(separator: "\n\n")
        }
        .joined(separator: "\n\n====\n\n")  // separator between each withdrawal
      sections.append(
        "==\(Strings.Wallet.signCardanoTxRequestDetailsWithdrawalsLabel)==\n\n"
          + "\(withdrawalDetails)"
      )
    }

    if let scriptDataHash = txDetails.scriptDataHash {
      sections.append(
        "==\(Strings.Wallet.signCardanoTxRequestDetailsScriptDataHashLabel)==\n\n"
          + scriptDataHash
      )
    }

    if let collateral = txDetails.collateral, !collateral.isEmpty {
      let collateralDetails =
        collateral
        .map {
          cardanoUtxoDisplayString(
            $0,
            label: Strings.Wallet.signCardanoTxRequestDetailsCollateralLabel
          )
        }
        .joined(separator: "\n\n====\n\n")  // separator between each collateral input
      sections.append(
        "==\(Strings.Wallet.signCardanoTxRequestDetailsCollateralLabel)==\n\n"
          + "\(collateralDetails)"
      )
    }

    if let collateralReturn = txDetails.collateralReturn {
      sections.append(
        "==\(Strings.Wallet.signCardanoTxRequestDetailsCollateralReturnLabel)==\n\n"
          + "\(cardanoOutputDisplayString(collateralReturn))"
      )
    }

    if let totalCollateral = txDetails.totalCollateral {
      sections.append(
        "==\(Strings.Wallet.signCardanoTxRequestDetailsTotalCollateralLabel)==\n\n"
          + "\(Strings.Wallet.valueLabel):\n\(totalCollateral)"
      )
    }

    return sections.joined(separator: "\n\n\n\n")
  }

  private var account: BraveWallet.AccountInfo {
    currentRequest.account
  }

  private var currentRequestDappOriginInfo: BraveWallet.DappOriginInfo {
    switch currentRequest.request {
    case .solana(let request):
      return request.dappOriginInfo
    case .cardano(let request):
      return request.dappOriginInfo
    }
  }

  private var currentRequestId: Int32 {
    currentRequest.id
  }

  var body: some View {
    ScrollView(.vertical) {
      VStack {
        VStack(spacing: 12) {
          HStack {
            if let network = self.network {
              Text(network.chainName)
                .font(.callout)
                .foregroundColor(Color(braveSystemName: .textPrimary))
            }
            Spacer()
            if requests.count > 1 {
              HStack {
                Spacer()
                Text(
                  String.localizedStringWithFormat(
                    Strings.Wallet.transactionCount,
                    txIndex + 1,
                    requests.count
                  )
                )
                .fontWeight(.semibold)
                Button(action: next) {
                  Text(Strings.Wallet.next)
                    .fontWeight(.semibold)
                    .foregroundColor(Color(braveSystemName: .textInteractive))
                }
              }
            }
          }
          VStack(spacing: 12) {
            Blockie(address: account.blockieSeed)
              .frame(
                width: min(blockieSize, maxBlockieSize),
                height: min(blockieSize, maxBlockieSize)
              )
            AddressView(address: account.address) {
              Text(account.name)
            }
            .foregroundColor(Color(braveSystemName: .textPrimary))
            .font(.callout)
            Text(dappOriginInfo: currentRequestDappOriginInfo)
              .foregroundColor(Color(braveSystemName: .textPrimary))
              .font(.subheadline)
              .multilineTextAlignment(.center)
          }
          .accessibilityElement(children: .combine)
          Text(Strings.Wallet.signatureRequestSubtitle)
            .font(.title3.weight(.semibold))
            .foregroundColor(Color(braveSystemName: .textPrimary))
        }
        .padding(.horizontal, 8)
        if showWarning {
          SignMessageWarningView()
            .padding(.vertical, 12)
            .padding(.horizontal, 20)
        } else {
          switch currentRequest.request {
          case .solana:
            divider
              .padding(.vertical, 8)
            SignTxRequestStaticTextView(text: instructionsDisplayString())
              .background(
                Color(.secondarySystemGroupedBackground),
                in: .rect(cornerRadius: 10, style: .continuous)
              )
          case .cardano(let request):
            // View Mode
            VStack(spacing: 12) {
              Picker("", selection: $viewMode) {
                Text(Strings.Wallet.confirmationViewModeDetails).tag(ViewMode.details)
                Text(Strings.Wallet.confirmationViewModeTransaction).tag(ViewMode.transaction)
              }
              .pickerStyle(SegmentedPickerStyle())
              Group {
                switch viewMode {
                case .transaction:
                  SignTxRequestStaticTextView(
                    text: request.rawTxData
                  )
                case .details:
                  SignTxRequestStaticTextView(
                    text: instructionsDisplayString()
                  )
                }
              }
              .frame(maxWidth: .infinity)
              .background(
                Color(.secondarySystemGroupedBackground),
                in: .rect(cornerRadius: 10, style: .continuous)
              )
            }
          }
        }
        buttonsContainer
          .padding(.top)
          .opacity(sizeCategory.isAccessibilityCategory ? 0 : 1)
          .accessibility(hidden: sizeCategory.isAccessibilityCategory)
      }
      .padding()
    }
    .navigationBarTitleDisplayMode(.inline)
    .navigationTitle(Text(navigationTitle))
    .background(Color(.systemGroupedBackground).edgesIgnoringSafeArea(.all))
    .task(id: signDelayKey) {
      let requestId = currentRequestId
      try? await Task.sleep(for: WalletConstants.confirmationDisabledDelay)
      guard !Task.isCancelled else { return }
      signEnabledRequestId = requestId
    }
  }

  @ViewBuilder private var buttonsContainer: some View {
    if sizeCategory.isAccessibilityCategory {
      VStack {
        buttons
      }
    } else {
      HStack {
        buttons
      }
    }
  }

  @ViewBuilder private var buttons: some View {
    if showWarning {
      cancelButton
      Button {  // Continue
        guard !isSignDelayed else { return }
        signEnabledRequestId = nil
        showWarning = false
      } label: {
        Text(Strings.Wallet.continueButtonTitle)
      }
      .buttonStyle(.filled)
      .controlSize(.large)
      .disabled(txIndex != 0 || isSignDelayed)
    } else {
      cancelButton
      Button {  // approve
        guard !isSignDelayed else { return }
        switch currentRequest.request {
        case .solana:
          cryptoStore.handleWebpageRequestResponse(
            .signSolTransactions(approved: true, id: currentRequestId)
          )
        case .cardano:
          cryptoStore.handleWebpageRequestResponse(
            .signCardanoTransactions(approved: true, id: currentRequestId)
          )
        }
        if requests.count == 1 {
          onDismiss()
        }
      } label: {
        Label(Strings.Wallet.sign, braveSystemImage: "leo.key")
          .fixedSize(horizontal: true, vertical: false)
          .imageScale(.large)
      }
      .buttonStyle(.filled)
      .controlSize(.large)
      .disabled(txIndex != 0 || isSignDelayed)
    }
  }

  @ViewBuilder private var cancelButton: some View {
    Button {  // cancel
      switch currentRequest.request {
      case .solana:
        cryptoStore.handleWebpageRequestResponse(
          .signSolTransactions(approved: false, id: currentRequestId)
        )
      case .cardano:
        cryptoStore.handleWebpageRequestResponse(
          .signCardanoTransactions(approved: false, id: currentRequestId)
        )
      }
      if requests.count == 1 {
        onDismiss()
      }
    } label: {
      Label(Strings.cancelButtonTitle, systemImage: "xmark")
        .fixedSize(horizontal: true, vertical: false)
        .imageScale(.large)
    }
    .buttonStyle(.outline)
    .controlSize(.large)
  }

  @ViewBuilder private var divider: some View {
    VStack {
      Text(Strings.Wallet.solanaSignTransactionDetails)
        .font(.subheadline.weight(.semibold))
        .foregroundColor(Color(braveSystemName: .textPrimary))
      HStack {
        LinearGradient(braveSystemName: .toolbarBackground)
      }
      .frame(height: 4)
    }
  }

  private func next() {
    if txIndex + 1 < requests.count {
      txIndex += 1
    } else {
      txIndex = 0
    }
  }
}

struct SignMessageWarningView: View {
  @Environment(\.openURL) private var openWalletURL

  var body: some View {
    VStack(alignment: .leading, spacing: 8) {
      Group {
        Label(Strings.Wallet.signTransactionSignRisk, systemImage: "exclamationmark.triangle")
          .font(.subheadline.weight(.semibold))
          .foregroundColor(Color(UIColor(braveSystemName: .systemfeedbackErrorText)))
          .padding(.top, 12)
        Text(Strings.Wallet.solanaSignTransactionWarning)
          .font(.subheadline)
          .foregroundColor(Color(UIColor(braveSystemName: .systemfeedbackErrorText)))
        Button {
          openWalletURL(WalletConstants.signTransactionRiskLink)
        } label: {
          Text(Strings.Wallet.learnMoreButton)
            .font(.subheadline)
            .foregroundColor(Color(braveSystemName: .textInteractive))
        }
        .padding(.bottom, 12)
      }
      .padding(.horizontal, 12)
    }
    .background(
      Color(braveSystemName: .systemfeedbackErrorBackground)
        .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
    )
  }
}

struct SignTxRequestStaticTextView: View {
  var text: String

  var body: some View {
    VStack(alignment: .leading) {
      StaticTextView(text: text)
        .frame(maxWidth: .infinity)
        .frame(height: 200)
        .background(Color(.tertiarySystemGroupedBackground))
        .clipShape(RoundedRectangle(cornerRadius: 5, style: .continuous))
    }
    .padding()
  }
}

#if DEBUG
struct SignTransaction_Previews: PreviewProvider {
  static var previews: some View {
    SignTransactionView(
      networkStore: .previewStore,
      requests: [
        BraveWallet.SignSolTransactionsRequest(
          dappOriginInfo: .init(
            originSpec: "https://app.uniswap.org",
            eTldPlusOne: "uniswap.org"
          ),
          id: 0,
          from: BraveWallet.AccountInfo.previewAccount.accountId,
          txDatas: [.init()],
          rawMessages: [.init()],
          chainId: BraveWallet.ChainId(coin: .sol, chainId: BraveWallet.SolanaMainnet)
        )
      ].map {
        SignTransactionRequestItem(request: .solana($0), account: .previewAccount)
      },
      cryptoStore: .previewStore,
      onDismiss: {}
    )
    .previewColorSchemes()
  }
}
#endif
