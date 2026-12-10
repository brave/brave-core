// Copyright 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import DesignSystem
import Foundation
import LocalAuthentication
import Strings
import SwiftUI

struct RecoverWalletView: View {
  @ObservedObject var keyringStore: KeyringStore
  // Used to dismiss all of Wallet.
  let dismissAction: () -> Void

  @State private var isLegacyEthSeedFormat: Bool = false
  @State private var recoveryWords: [String] = .init(repeating: "", count: 12)
  @State private var newPassword: String?
  @State private var isShowingCreateNewPassword: Bool = false
  @State private var phraseError: RecoveryPhraseError?
  @State private var isShowingImportedAccountsWarning: Bool = false
  @State private var isShowingBiometricSetup: Bool = false
  @State private var showImportedAccountsWarningAfterPasswordSheetDismissal: Bool = false
  @State private var importedAccountsConfirmation: String = ""
  @State private var verifiedRecoveryPhrase: RecoveryPhraseInput?
  @State private var recoveryPhraseBeingVerified: RecoveryPhraseInput?
  // Set synchronously so repeated taps can't start a second recovery before
  // `keyringStore.isRecoveringWallet` is set inside the spawned task.
  @State private var isRecoverInFlight: Bool = false

  private var currentRecoveryPhrase: RecoveryPhraseInput {
    .init(words: recoveryWords, isLegacyEthSeedFormat: isLegacyEthSeedFormat)
  }

  private var isVerifyingRecoveryPhrase: Bool {
    recoveryPhraseBeingVerified == currentRecoveryPhrase
  }

  private var isContinueDisabled: Bool {
    !recoveryWords.allSatisfy({ !$0.isEmpty })
      || keyringStore.isRecoveringWallet
      || isRecoverInFlight
      || isVerifyingRecoveryPhrase
      || phraseError != nil
  }

  private var importedAccountsConfirmationPhrase: String {
    Strings.Wallet.recoveryImportedAccountsConfirmationPhrase
  }

  private var hasConfirmedImportedAccountsRemoval: Bool {
    // Exact match, like the desktop reset wallet confirmation.
    importedAccountsConfirmation == importedAccountsConfirmationPhrase
  }

  private var isBiometricsAvailable: Bool {
    LAContext().canEvaluatePolicy(.deviceOwnerAuthenticationWithBiometrics, error: nil)
  }

  var body: some View {
    PhraseInputView(
      title: Strings.Wallet.recoverWalletTitle,
      subtitle: Strings.Wallet.recoverWalletSubtitle,
      recoveryWords: $recoveryWords,
      isLegacyEthSeedFormat: $isLegacyEthSeedFormat,
      phraseError: $phraseError,
      isLoading: isVerifyingRecoveryPhrase,
      isContinueDisabled: isContinueDisabled,
      continueAction: verifyAndContinueRecovery
    )
    .onChange(of: currentRecoveryPhrase) { _, _ in
      phraseError = nil
      verifiedRecoveryPhrase = nil
      recoveryPhraseBeingVerified = nil
    }
    .navigationBarBackButtonHidden(keyringStore.isRecoveringWallet || isShowingBiometricSetup)
    .overlay {
      if keyringStore.isRecoveringWallet {
        CreatingWalletView()
          .ignoresSafeArea()
          .frame(maxWidth: .infinity, maxHeight: .infinity)
      } else if isShowingBiometricSetup {
        BiometricView(keyringStore: keyringStore) {
          finishBiometricSetup()
        }
        .background(Color(braveSystemName: .containerBackground).ignoresSafeArea())
      }
    }
    .toolbar {
      ToolbarItem(placement: .navigationBarLeading) {
        if keyringStore.isRecoveringWallet {
          Button(action: dismissAction) {
            Image("wallet-dismiss", bundle: .module)
              .renderingMode(.template)
              .foregroundColor(Color(braveSystemName: .iconInteractive))
          }
        }
      }
    }
    .sheet(
      isPresented: $isShowingCreateNewPassword,
      onDismiss: {
        if showImportedAccountsWarningAfterPasswordSheetDismissal {
          showImportedAccountsWarningAfterPasswordSheetDismissal = false
          isShowingImportedAccountsWarning = true
        }
      }
    ) {
      NavigationStack {
        CreateWalletView(
          keyringStore: keyringStore,
          setupSelections: .init(setupOption: .restore, networks: []),
          onValidPasswordEntered: {
            performRecover(password: $0, allowImportedAccountRemoval: false)
          },
          dismissAction: dismissAction
        )
        .toolbar {
          ToolbarItemGroup(placement: .destructiveAction) {
            Button(Strings.CancelString) {
              isShowingCreateNewPassword = false
            }
          }
        }
      }
    }
    .sheet(isPresented: $isShowingImportedAccountsWarning) {
      importedAccountsWarningSheet
    }
    .onDisappear {
      // Wallet may be dismissed while recovery is in flight or biometric setup
      // is pending; the flag is only meaningful while this view is visible.
      keyringStore.isRestoreFromUnlockBiometricsPromptVisible = false
      // The biometric setup consuming the password lives in this view.
      keyringStore.discardRecoveryBiometricPassword()
      clearSensitiveState()
    }
  }

  /// Drops references to the recovery phrase and password once the view is hidden.
  private func clearSensitiveState() {
    recoveryWords = .init(repeating: "", count: recoveryWords.count)
    verifiedRecoveryPhrase = nil
    recoveryPhraseBeingVerified = nil
    newPassword = nil
    importedAccountsConfirmation = ""
  }

  private var importedAccountsWarningSheet: some View {
    VStack(alignment: .leading, spacing: 24) {
      Text(Strings.Wallet.recoveryImportedAccountsWarningTitle)
        .font(.title2.weight(.semibold))
        .foregroundColor(Color(braveSystemName: .textPrimary))
        .fixedSize(horizontal: false, vertical: true)
      importedAccountsWarningBody
      HStack(spacing: 16) {
        Button {
          closeImportedAccountsWarning()
          // Let the next Continue prompt for a password again.
          newPassword = nil
        } label: {
          Text(Strings.CancelString)
            .frame(maxWidth: .infinity)
        }
        .buttonStyle(.outline)
        .controlSize(.large)
        Button(role: .destructive) {
          guard let newPassword, hasConfirmedImportedAccountsRemoval else { return }
          closeImportedAccountsWarning()
          performRecover(password: newPassword, allowImportedAccountRemoval: true)
        } label: {
          Text(Strings.Wallet.recoveryImportedAccountsWarningConfirm)
            .frame(maxWidth: .infinity)
        }
        .buttonStyle(.filled)
        .controlSize(.large)
        .disabled(!hasConfirmedImportedAccountsRemoval)
      }
    }
    .padding(24)
    .frame(maxWidth: .infinity, alignment: .leading)
    .presentationDetents([.medium])
    .interactiveDismissDisabled()
  }

  @ViewBuilder private var importedAccountsWarningBody: some View {
    let confirmationPrompt = String.localizedStringWithFormat(
      Strings.Wallet.recoveryImportedAccountsConfirmation,
      importedAccountsConfirmationPhrase
    )
    Text(Strings.Wallet.recoveryImportedAccountsWarningDescription)
      .font(.body)
      .foregroundColor(Color(braveSystemName: .textSecondary))
      .fixedSize(horizontal: false, vertical: true)
    Text(confirmationPrompt)
      .font(.subheadline)
      .foregroundColor(Color(braveSystemName: .textPrimary))
    TextField(
      importedAccountsConfirmationPhrase,
      text: $importedAccountsConfirmation
    )
    .textFieldStyle(BraveTextFieldStyle())
    .textInputAutocapitalization(.sentences)
    .autocorrectionDisabled()
    .accessibilityLabel(confirmationPrompt)
  }

  private func closeImportedAccountsWarning() {
    isShowingImportedAccountsWarning = false
    importedAccountsConfirmation = ""
  }

  /// Verifies the phrase only on Continue: verification runs non-cancellable
  /// PBKDF2 key derivation, so it must not run per keystroke.
  private func verifyAndContinueRecovery() {
    let input = currentRecoveryPhrase
    if verifiedRecoveryPhrase == input {
      continueRecovery()
      return
    }
    guard input.words.allSatisfy({ !$0.isEmpty }), recoveryPhraseBeingVerified != input
    else { return }
    phraseError = nil
    recoveryPhraseBeingVerified = input
    Task { @MainActor in
      let result = await keyringStore.verifyMnemonicForRecovery(
        words: input.words,
        isLegacyEthSeedFormat: input.isLegacyEthSeedFormat
      )
      guard currentRecoveryPhrase == input else { return }
      recoveryPhraseBeingVerified = nil
      if result == .success {
        verifiedRecoveryPhrase = input
        continueRecovery()
      } else {
        phraseError = recoveryPhraseError(for: result)
      }
    }
  }

  private func recoveryPhraseError(
    for result: BraveWallet.RecoverWalletResult
  ) -> RecoveryPhraseError {
    switch result {
    case .invalidMnemonic:
      return .invalidMnemonic
    case .mnemonicMismatch:
      return .mnemonicMismatch
    case .success, .importedAccountsPresent, .internalError:
      return .internalError
    @unknown default:
      return .internalError
    }
  }

  private func continueRecovery() {
    if let newPassword, !newPassword.isEmpty {
      performRecover(password: newPassword, allowImportedAccountRemoval: false)
    } else {
      isShowingCreateNewPassword = true
    }
  }

  private func performRecover(password: String, allowImportedAccountRemoval: Bool) {
    guard !isRecoverInFlight else { return }
    isRecoverInFlight = true
    Task { @MainActor in
      defer { isRecoverInFlight = false }
      newPassword = password
      phraseError = nil
      let shouldShowBiometricSetup = isBiometricsAvailable
      if shouldShowBiometricSetup {
        keyringStore.isRestoreFromUnlockBiometricsPromptVisible = true
      }
      let result = await keyringStore.recoverWallet(
        words: recoveryWords,
        password: password,
        isLegacyEthSeedFormat: isLegacyEthSeedFormat,
        allowImportedAccountRemoval: allowImportedAccountRemoval,
        savePasswordForBiometrics: shouldShowBiometricSetup
      )
      switch result {
      case .success:
        isShowingCreateNewPassword = false
        if shouldShowBiometricSetup {
          isShowingBiometricSetup = true
        } else {
          keyringStore.isRestoreFromUnlockBiometricsPromptVisible = false
        }
      case .invalidMnemonic:
        keyringStore.isRestoreFromUnlockBiometricsPromptVisible = false
        isShowingCreateNewPassword = false
        phraseError = .invalidMnemonic
      case .mnemonicMismatch:
        keyringStore.isRestoreFromUnlockBiometricsPromptVisible = false
        isShowingCreateNewPassword = false
        phraseError = .mnemonicMismatch
      case .importedAccountsPresent:
        keyringStore.isRestoreFromUnlockBiometricsPromptVisible = false
        if isShowingCreateNewPassword {
          showImportedAccountsWarningAfterPasswordSheetDismissal = true
          isShowingCreateNewPassword = false
        } else {
          isShowingImportedAccountsWarning = true
        }
      case .internalError:
        keyringStore.isRestoreFromUnlockBiometricsPromptVisible = false
        isShowingCreateNewPassword = false
        phraseError = .internalError
      @unknown default:
        keyringStore.isRestoreFromUnlockBiometricsPromptVisible = false
        isShowingCreateNewPassword = false
        phraseError = .internalError
      }
    }
  }

  private func finishBiometricSetup() {
    isShowingBiometricSetup = false
    keyringStore.isRestoreFromUnlockBiometricsPromptVisible = false
  }
}

#if DEBUG
struct RecoverWalletView_Previews: PreviewProvider {
  static var previews: some View {
    NavigationStack {
      RecoverWalletView(
        keyringStore: .previewStoreWithWalletCreated,
        dismissAction: {}
      )
    }
    .previewLayout(.sizeThatFits)
    .previewColorSchemes()
  }
}
#endif
