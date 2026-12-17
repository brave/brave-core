// Copyright 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveStrings
import DesignSystem
import SwiftUI

/// View for showing `SignMessageRequest` for
/// ethSignTypedData, ethStandardSignData, & solanaSignData
struct SignMessageRequestView: View {

  let account: BraveWallet.AccountInfo
  let request: BraveWallet.SignMessageRequest
  let network: BraveWallet.NetworkInfo?
  let requestIndex: Int
  let requestCount: Int
  /// A map between request id and a boolean value indicates this request message is displayed as
  /// its original content.
  @Binding var showOrignalMessage: [Int32: Bool]
  var nextTapped: () -> Void
  var action: (_ approved: Bool) -> Void

  @State private var isWarningShown: Bool = false

  /// The request whose sign button has been visible long enough to accept a
  /// tap. Nil until the delay elapses, and stale as soon as a new request is
  /// shown, so a tap aimed elsewhere cannot approve a request that was just
  /// drawn.
  @State private var signEnabledRequestId: Int32?

  private var isSignDelayed: Bool {
    signEnabledRequestId != request.id
  }

  /// Dismissing the warning swaps `Continue` for `Sign` in place, so the step
  /// is part of the key to make `Sign` wait out its own delay.
  private var signDelayKey: String {
    "\(request.id)-\(isWarningShown)"
  }

  @Environment(\.sizeCategory) private var sizeCategory
  @ScaledMetric private var blockieSize = 54
  private let maxBlockieSize: CGFloat = 108

  /// Header containing the current requests network chain name, and a `1 of N` & `Next` button when there are multiple requests.
  private var requestsHeader: some View {
    HStack {
      if let network {
        Text(network.chainName)
          .font(.callout)
          .foregroundColor(Color(braveSystemName: .textPrimary))
      }
      Spacer()
      if requestCount > 1 {
        NextIndexButton(
          currentIndex: requestIndex,
          count: requestCount,
          nextTapped: nextTapped
        )
      }
    }
  }

  private var accountInfoAndOrigin: some View {
    VStack(spacing: 8) {
      Blockie(address: account.blockieSeed)
        .frame(width: min(blockieSize, maxBlockieSize), height: min(blockieSize, maxBlockieSize))
      AddressView(address: account.address) {
        VStack(spacing: 4) {
          Text(account.name)
            .font(.subheadline.weight(.semibold))
            .foregroundColor(Color(braveSystemName: .textPrimary))
          Text(account.address.truncatedAddress)
            .font(.subheadline.weight(.semibold))
            .foregroundColor(Color(braveSystemName: .textSecondary))
        }
      }
      Text(dappOriginInfo: request.dappOriginInfo)
        .font(.caption)
        .foregroundColor(Color(braveSystemName: .textPrimary))
        .multilineTextAlignment(.center)
    }
    .accessibilityElement(children: .combine)
  }

  var body: some View {
    ScrollView {
      VStack {
        requestsHeader

        VStack(spacing: 12) {
          accountInfoAndOrigin

          Text(Strings.Wallet.signatureRequestSubtitle)
            .font(.headline)
            .foregroundColor(Color(braveSystemName: .textPrimary))
        }
        .padding(.vertical, 32)

        if isWarningShown {
          SignMessageWarningView()
            .padding(.vertical, 12)
            .padding(.horizontal, 20)
        } else {
          SignMessageRequestContentView(
            request: request,
            showOrignalMessage: $showOrignalMessage
          )
        }

        buttonsContainer
          .padding(.top)
          .opacity(sizeCategory.isAccessibilityCategory ? 0 : 1)
          .accessibility(hidden: sizeCategory.isAccessibilityCategory)
      }
      .padding()
    }
    .foregroundColor(Color(braveSystemName: .textPrimary))
    .overlay(alignment: .bottom) {
      if sizeCategory.isAccessibilityCategory {
        buttonsContainer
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
    }
    .navigationTitle(Strings.Wallet.signatureRequestTitle)
    .onAppear {
      isWarningShown = request.signData.isWarningsNeeded
    }
    .task(id: signDelayKey) {
      try? await Task.sleep(for: WalletConstants.confirmationDisabledDelay)
      guard !Task.isCancelled else { return }
      signEnabledRequestId = request.id
    }
  }

  /// Cancel & Sign button container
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

  /// Cancel and Sign buttons
  @ViewBuilder private var buttons: some View {
    if isWarningShown {
      cancelButton
      Button {  // Continue
        guard !isSignDelayed else { return }
        signEnabledRequestId = nil
        isWarningShown = false
      } label: {
        Text(Strings.Wallet.continueButtonTitle)
      }
      .buttonStyle(.filled)
      .controlSize(.large)
      .disabled(isSignDelayed)
    } else {
      cancelButton
      Button {  // approve
        guard !isSignDelayed else { return }
        action(true)
      } label: {
        Label(Strings.Wallet.sign, braveSystemImage: "leo.key")
          .imageScale(.large)
      }
      .buttonStyle(.filled)
      .controlSize(.large)
      .disabled(requestIndex != 0 || isSignDelayed)
    }
  }

  @ViewBuilder private var cancelButton: some View {
    Button {  // cancel
      action(false)
    } label: {
      Label(Strings.cancelButtonTitle, systemImage: "xmark")
        .imageScale(.large)
    }
    .buttonStyle(.outline)
    .controlSize(.large)
    .disabled(requestIndex != 0)
  }
}

/// View that displays the current index, total number of items and a `Next` button to move to next index.
struct NextIndexButton: View {

  let currentIndex: Int
  let count: Int
  let nextTapped: () -> Void

  var body: some View {
    HStack {
      Text(
        String.localizedStringWithFormat(Strings.Wallet.transactionCount, currentIndex + 1, count)
      )
      .fontWeight(.semibold)
      Button {
        nextTapped()
      } label: {
        Text(Strings.Wallet.next)
          .fontWeight(.semibold)
          .foregroundColor(Color(braveSystemName: .textInteractive))
      }
    }
  }
}
