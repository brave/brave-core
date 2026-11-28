// Copyright 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import DesignSystem
import Foundation
import Strings
import SwiftUI

enum RecoveryPhraseError: LocalizedError, Equatable {
  case invalidMnemonic
  case mnemonicMismatch
  case internalError

  var errorDescription: String? {
    switch self {
    case .invalidMnemonic:
      return Strings.Wallet.restoreWalletPhraseInvalidError
    case .mnemonicMismatch:
      return Strings.Wallet.recoveryPhraseMismatchError
    case .internalError:
      return Strings.Wallet.recoveryWalletInternalError
    }
  }
}

struct RecoveryPhraseInput: Hashable {
  let words: [String]
  let isLegacyEthSeedFormat: Bool
}

struct PhraseInputView: View {
  let title: String
  let subtitle: String
  @Binding var recoveryWords: [String]
  @Binding var isLegacyEthSeedFormat: Bool
  @Binding var phraseError: RecoveryPhraseError?
  let isLoading: Bool
  let isContinueDisabled: Bool
  let continueAction: () -> Void

  @Environment(\.sizeCategory) private var sizeCategory
  @State private var isRevealRecoveryWords: Bool = true

  private var isTwelvePhrase: Bool {
    recoveryWords.count == .walletTwelveRecoveryPhraseNumber
  }

  private var numberOfColumns: Int {
    sizeCategory.isAccessibilityCategory ? 2 : 3
  }

  var body: some View {
    ScrollView {
      VStack(spacing: 40) {
        VStack(spacing: 14) {
          Text(title)
            .font(.title)
            .foregroundColor(Color(uiColor: WalletV2Design.textPrimary))
          Text(subtitle)
            .font(.subheadline)
            .foregroundColor(Color(uiColor: WalletV2Design.textSecondary))
        }
        .multilineTextAlignment(.center)
        .fixedSize(horizontal: false, vertical: true)
        recoveryWordFields
        if let phraseError {
          errorLabel(phraseError)
        }
        recoveryPhraseOptions
        WalletLoadingButton(isLoading: isLoading) {
          continueAction()
        } label: {
          Text(Strings.Wallet.continueButtonTitle)
            .frame(maxWidth: .infinity)
        }
        .buttonStyle(.filled)
        .controlSize(.large)
        .disabled(isContinueDisabled)
      }
    }
    .padding()
    .frame(maxWidth: .infinity, maxHeight: .infinity)
    .background(Color(braveSystemName: .containerBackground).edgesIgnoringSafeArea(.all))
    .onChange(of: recoveryWords) { oldValue, newValue in
      handleRecoveryWordsChanged(oldValue: oldValue, newValue: newValue)
    }
  }

  private var recoveryWordFields: some View {
    let columns: [GridItem] = (0..<numberOfColumns).map { _ in .init(.flexible()) }
    return LazyVGrid(columns: columns, spacing: 8) {
      ForEach(recoveryWords.indices, id: \.self) { index in
        VStack(alignment: .leading, spacing: 10) {
          if isRevealRecoveryWords {
            TextField(
              String.localizedStringWithFormat(
                Strings.Wallet.restoreWalletPhrasePlaceholder,
                index + 1
              ),
              text: $recoveryWords[index]
            )
            .customPrivacySensitive()
            .autocapitalization(.none)
            .disableAutocorrection(true)
            .foregroundColor(Color(braveSystemName: .textPrimary))
          } else {
            SecureField(
              String.localizedStringWithFormat(
                Strings.Wallet.restoreWalletPhrasePlaceholder,
                index + 1
              ),
              text: $recoveryWords[index]
            )
            .customPrivacySensitive()
            .textContentType(.newPassword)
          }
          Divider()
        }
      }
    }
    .padding(.horizontal)
  }

  private var recoveryPhraseOptions: some View {
    VStack(spacing: 20) {
      HStack {
        Button {
          // Standard wallets use 12 or 24 words; legacy wallets always use 24.
          // Switching phrase length resets legacy mode and all entered words.
          isLegacyEthSeedFormat = false
          resignFirstResponder()
          recoveryWords = .init(
            repeating: "",
            count: !isTwelvePhrase
              ? .walletTwelveRecoveryPhraseNumber : .walletTwentyFourRecoveryPhraseNumber
          )
          phraseError = nil
        } label: {
          Text(
            !isTwelvePhrase
              ? Strings.Wallet.restoreWalletImportWithTwelvePhrases
              : Strings.Wallet.restoreWalletImportFromTwentyFourPhrases
          )
          .fontWeight(.medium)
          .foregroundColor(Color(braveSystemName: .textInteractive))
        }
        Spacer()
        Button {
          isRevealRecoveryWords.toggle()
        } label: {
          Image(braveSystemName: isRevealRecoveryWords ? "leo.eye.off" : "leo.eye.on")
            .foregroundColor(Color(braveSystemName: .textPrimary))
        }
      }
      if !isTwelvePhrase {
        Toggle(isOn: $isLegacyEthSeedFormat) {
          Text(Strings.Wallet.restoreLegacyBraveWalletToggleLabel)
            .fontWeight(.medium)
            .foregroundColor(Color(braveSystemName: .textInteractive))
        }
        .tint(Color(braveSystemName: .primitivePrimary40))
      }
    }
    .padding(.horizontal, 16)
  }

  private func errorLabel(_ error: RecoveryPhraseError) -> some View {
    HStack(spacing: 12) {
      Image(braveSystemName: "leo.warning.circle-filled")
        .renderingMode(.template)
        .foregroundColor(Color(braveSystemName: .systemfeedbackErrorIcon))
      Text(error.localizedDescription)
        .multilineTextAlignment(.leading)
        .font(.callout)
      Spacer()
    }
    .padding(12)
    .background(
      Color(braveSystemName: .systemfeedbackErrorBackground),
      in: RoundedRectangle(cornerRadius: 10, style: .continuous)
    )
  }

  private func handleRecoveryWordsChanged(oldValue: [String], newValue: [String]) {
    let changedIndex = zip(oldValue, newValue).enumerated().first(where: { $1.0 != $1.1 })?.offset
    // A multi-character change indicates that the user pasted one or more words.
    guard let changedIndex,
      let oldInput = oldValue[safe: changedIndex],
      let newInput = newValue[safe: changedIndex],
      abs(newInput.count - oldInput.count) > 1
    else {
      return
    }

    let phrases = newInput.split(separator: " ")
    if (isTwelvePhrase && phrases.count == 12) || (!isTwelvePhrase && phrases.count == 24) {
      // Pasting a complete recovery phrase fills every field.
      recoveryWords = phrases.map(String.init)
    } else {
      // A partial phrase fills fields starting at the paste location. Ignore words
      // that do not fit in the remaining fields.
      var nextIndex = changedIndex
      var updatedWords = recoveryWords
      for phrase in phrases where nextIndex < updatedWords.count {
        updatedWords[nextIndex] = String(phrase)
        nextIndex += 1
      }
      recoveryWords = updatedWords
    }
    resignFirstResponder()
  }

  private func resignFirstResponder() {
    UIApplication.shared.sendAction(
      #selector(UIResponder.resignFirstResponder),
      to: nil,
      from: nil,
      for: nil
    )
  }
}
