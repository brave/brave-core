// Copyright 2021 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import DesignSystem
import Preferences
import Strings
import SwiftUI

struct RestoreWalletView: View {
  @ObservedObject var keyringStore: KeyringStore
  let setupSelections: OnboardingSetupSelections
  // Used to dismiss all of Wallet
  let dismissAction: () -> Void

  @State private var isLegacyEthSeedFormat: Bool = false
  @State private var recoveryWords: [String] = .init(repeating: "", count: 12)
  @State private var newPassword: String?
  @State private var isShowingCreateNewPassword: Bool = false
  @State private var phraseError: RecoveryPhraseError?

  private var isContinueDisabled: Bool {
    !recoveryWords.allSatisfy({ !$0.isEmpty }) || keyringStore.isRestoringWallet
  }

  private var isShowingCreatingWallet: Bool {
    keyringStore.isCreatingWallet || keyringStore.isRestoringWallet
  }

  var body: some View {
    PhraseInputView(
      title: Strings.Wallet.restoreWalletTitle,
      subtitle: Strings.Wallet.restoreWalletSubtitle,
      recoveryWords: $recoveryWords,
      isLegacyEthSeedFormat: $isLegacyEthSeedFormat,
      phraseError: $phraseError,
      isLoading: false,
      isContinueDisabled: isContinueDisabled,
      continueAction: continueRestore
    )
    .onChange(of: recoveryWords) { _, _ in
      phraseError = nil
    }
    .navigationBarBackButtonHidden(isShowingCreatingWallet)
    .overlay {
      if isShowingCreatingWallet {
        CreatingWalletView()
          .ignoresSafeArea()
          .frame(maxWidth: .infinity, maxHeight: .infinity)
      }
    }
    .toolbar {
      ToolbarItem(placement: .navigationBarLeading) {
        if isShowingCreatingWallet {
          Button(action: dismissAction) {
            Image("wallet-dismiss", bundle: .module)
              .renderingMode(.template)
              .foregroundColor(Color(braveSystemName: .iconInteractive))
          }
        }
      }
    }
    .sheet(isPresented: $isShowingCreateNewPassword) {
      NavigationStack {
        CreateWalletView(
          keyringStore: keyringStore,
          setupSelections: setupSelections,
          onValidPasswordEntered: restoreWallet,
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
    .onDisappear {
      clearSensitiveState()
    }
  }

  /// Drops references to the recovery phrase and password once the view is hidden.
  private func clearSensitiveState() {
    recoveryWords = .init(repeating: "", count: recoveryWords.count)
    newPassword = nil
  }

  private func continueRestore() {
    if let newPassword, !newPassword.isEmpty {
      restoreWallet(newPassword)
    } else {
      isShowingCreateNewPassword = true
    }
  }

  private func restoreWallet(_ password: String) {
    Task { @MainActor in
      newPassword = password
      isShowingCreateNewPassword = false
      phraseError = nil
      let isMnemonicValid = await keyringStore.restoreWallet(
        words: recoveryWords,
        password: password,
        isLegacyEthSeedFormat: isLegacyEthSeedFormat,
        networks: setupSelections.networks
      )
      if isMnemonicValid {
        keyringStore.resetKeychainStoredPassword()
        if keyringStore.isOnboardingVisible {
          Preferences.Wallet.isOnboardingCompleted.value = true
        }
      } else {
        phraseError = .invalidMnemonic
      }
    }
  }
}

#if DEBUG
struct RestoreWalletView_Previews: PreviewProvider {
  static var previews: some View {
    NavigationStack {
      RestoreWalletView(
        keyringStore: .previewStore,
        setupSelections: .init(setupOption: .new, networks: []),
        dismissAction: {}
      )
    }
    .previewLayout(.sizeThatFits)
    .previewColorSchemes()
  }
}
#endif
