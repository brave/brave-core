// Copyright 2021 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import Combine
import XCTest

@testable import BraveWallet

class KeyringStoreTests: XCTestCase {

  private var cancellables: Set<AnyCancellable> = .init()

  private func setupServices() -> (
    BraveWallet.TestKeyringService, BraveWallet.TestJsonRpcService,
    BraveWallet.TestBraveWalletService
  ) {
    let currentNetwork: BraveWallet.NetworkInfo = .mockMainnet
    let currentChainId = currentNetwork.chainId
    let currentSelectedAccount: BraveWallet.AccountInfo = .mockEthAccount

    let keyringService = BraveWallet.TestKeyringService()
    keyringService._addObserver = { _ in }
    keyringService._isLocked = { $0(false) }
    keyringService._allAccounts = { completion in
      completion(
        .init(
          accounts: [currentSelectedAccount],
          selectedAccount: currentSelectedAccount,
          ethDappSelectedAccount: [currentSelectedAccount].first(where: { $0.coin == .eth }),
          solDappSelectedAccount: [currentSelectedAccount].first(where: { $0.coin == .sol }),
          adaDappSelectedAccount: nil,
          dotDappSelectedAccount: nil
        )
      )
    }
    keyringService._setSelectedAccount = { $1(true) }
    keyringService._isWalletBackedUp = { $0(true) }
    keyringService._isWalletCreated = { $0(true) }

    let rpcService = MockJsonRpcService()
    rpcService._chainIdForOrigin = { $2(currentChainId) }
    rpcService._network = { $2(currentNetwork) }

    let walletService = BraveWallet.TestBraveWalletService()
    walletService._addObserver = { _ in }

    return (keyringService, rpcService, walletService)
  }

  func testInitialSelectedAccount() {
    let (keyringService, rpcService, walletService) = setupServices()

    let store = KeyringStore(
      keyringService: keyringService,
      walletService: walletService,
      rpcService: rpcService
    )

    let initalSelectedAccountExpectation = expectation(description: "initalSelectedAccount")
    store.$selectedAccount
      .dropFirst()
      .collect(1)
      .sink { receivedValues in
        defer { initalSelectedAccountExpectation.fulfill() }
        guard let account = receivedValues.last else {
          XCTFail("account not updated")
          return
        }
        XCTAssertEqual(account.address, BraveWallet.AccountInfo.mockEthAccount.address)
      }
      .store(in: &cancellables)

    waitForExpectations(timeout: 1) { error in
      XCTAssertNil(error)
    }
  }

  @MainActor func testIsStrongPassword() async {
    let (keyringService, rpcService, walletService) = setupServices()
    let store = KeyringStore(
      keyringService: keyringService,
      walletService: walletService,
      rpcService: rpcService
    )

    let emptyPassword1 = ""
    var passwordStatus = await store.validatePassword(emptyPassword1)
    XCTAssertEqual(passwordStatus, .none)

    let invalidPassword2 = "1234"
    passwordStatus = await store.validatePassword(invalidPassword2)
    XCTAssertEqual(passwordStatus, .invalid)

    let validWeakPassword = "12345678"
    passwordStatus = await store.validatePassword(validWeakPassword)
    XCTAssertEqual(passwordStatus, .weak)

    let uuid = UUID().uuidString
    // first 30 characters of uuid
    let validMediumPassword = String(
      uuid[uuid.startIndex..<uuid.index(uuid.startIndex, offsetBy: 15)]
    )
    passwordStatus = await store.validatePassword(validMediumPassword)
    XCTAssertEqual(passwordStatus, .medium)

    let strongPassword = "LDKH66BJbLsHQPEAK@4_zak*"
    passwordStatus = await store.validatePassword(strongPassword)
    XCTAssertEqual(passwordStatus, .strong)
  }

  private let recoveryWords = Array(repeating: "word", count: 12)
  private let recoveryPassword = "LDKH66BJbLsHQPEAK@4_zak*"

  /// Test `recoverWallet` forwards arguments and on success keeps the password
  /// for biometrics and resets the stored keychain password.
  @MainActor func testRecoverWalletSuccess() async {
    let (keyringService, rpcService, walletService) = setupServices()
    var receivedMnemonic: String?
    var receivedPassword: String?
    var receivedAllowImportedAccountRemoval: Bool?
    keyringService._recoverWallet = { mnemonic, password, _, allowRemoval, completion in
      receivedMnemonic = mnemonic
      receivedPassword = password
      receivedAllowImportedAccountRemoval = allowRemoval
      completion(.success)
    }
    let keychain = TestableKeychain()
    var resetPasswordInKeychainCalled = false
    keychain._resetPasswordInKeychain = { _ in
      resetPasswordInKeychainCalled = true
      return true
    }
    let store = KeyringStore(
      keyringService: keyringService,
      walletService: walletService,
      rpcService: rpcService,
      keychain: keychain
    )

    let result = await store.recoverWallet(
      words: recoveryWords,
      password: recoveryPassword,
      isLegacyEthSeedFormat: false,
      allowImportedAccountRemoval: true,
      savePasswordForBiometrics: true
    )

    XCTAssertEqual(result, .success)
    XCTAssertEqual(receivedMnemonic, recoveryWords.joined(separator: " "))
    XCTAssertEqual(receivedPassword, recoveryPassword)
    XCTAssertEqual(receivedAllowImportedAccountRemoval, true)
    XCTAssertFalse(store.isRecoveringWallet)
    XCTAssertEqual(store.passwordToSaveInBiometric, recoveryPassword)
    XCTAssertTrue(resetPasswordInKeychainCalled)
  }

  /// Test `recoverWallet` does not keep the password when biometrics are not
  /// requested, or when the store was torn down while recovery was in flight.
  @MainActor func testRecoverWalletBiometricPasswordRetention() async {
    let (keyringService, rpcService, walletService) = setupServices()
    keyringService._recoverWallet = { $4(.success) }
    let store = KeyringStore(
      keyringService: keyringService,
      walletService: walletService,
      rpcService: rpcService,
      keychain: TestableKeychain()
    )

    var result = await store.recoverWallet(
      words: recoveryWords,
      password: recoveryPassword,
      isLegacyEthSeedFormat: false,
      allowImportedAccountRemoval: false,
      savePasswordForBiometrics: false
    )
    XCTAssertEqual(result, .success)
    XCTAssertNil(store.passwordToSaveInBiometric)

    store.tearDown()
    XCTAssertFalse(store.isObserving)
    result = await store.recoverWallet(
      words: recoveryWords,
      password: recoveryPassword,
      isLegacyEthSeedFormat: false,
      allowImportedAccountRemoval: false,
      savePasswordForBiometrics: true
    )
    XCTAssertEqual(result, .success)
    XCTAssertNil(store.passwordToSaveInBiometric)
  }

  /// Test `discardRecoveryBiometricPassword()` during an in-flight recovery
  /// prevents the password from being kept once recovery completes.
  @MainActor func testRecoverWalletDiscardBiometricPasswordInFlight() async {
    let (keyringService, rpcService, walletService) = setupServices()
    let recoverStartedExpectation = expectation(description: "recoverWallet started")
    var pendingCompletion: ((BraveWallet.RecoverWalletResult) -> Void)?
    keyringService._recoverWallet = { _, _, _, _, completion in
      pendingCompletion = completion
      recoverStartedExpectation.fulfill()
    }
    let store = KeyringStore(
      keyringService: keyringService,
      walletService: walletService,
      rpcService: rpcService,
      keychain: TestableKeychain()
    )

    let recovery = Task { @MainActor in
      await store.recoverWallet(
        words: recoveryWords,
        password: recoveryPassword,
        isLegacyEthSeedFormat: false,
        allowImportedAccountRemoval: false,
        savePasswordForBiometrics: true
      )
    }
    await fulfillment(of: [recoverStartedExpectation], timeout: 1)
    store.discardRecoveryBiometricPassword()
    pendingCompletion?(.success)

    let result = await recovery.value
    XCTAssertEqual(result, .success)
    XCTAssertTrue(store.isObserving)
    XCTAssertNil(store.passwordToSaveInBiometric)
  }

  /// Test `recoverWallet` returns service failures without side effects.
  @MainActor func testRecoverWalletFailureResults() async {
    let (keyringService, rpcService, walletService) = setupServices()
    var serviceResult: BraveWallet.RecoverWalletResult = .success
    keyringService._recoverWallet = { $4(serviceResult) }
    let keychain = TestableKeychain()
    var resetPasswordInKeychainCalled = false
    keychain._resetPasswordInKeychain = { _ in
      resetPasswordInKeychainCalled = true
      return true
    }
    let store = KeyringStore(
      keyringService: keyringService,
      walletService: walletService,
      rpcService: rpcService,
      keychain: keychain
    )

    let failures: [BraveWallet.RecoverWalletResult] = [
      .invalidMnemonic, .mnemonicMismatch, .importedAccountsPresent, .internalError,
    ]
    for failure in failures {
      serviceResult = failure
      let result = await store.recoverWallet(
        words: recoveryWords,
        password: recoveryPassword,
        isLegacyEthSeedFormat: false,
        allowImportedAccountRemoval: false,
        savePasswordForBiometrics: true
      )
      XCTAssertEqual(result, failure)
      XCTAssertFalse(store.isRecoveringWallet)
      XCTAssertNil(store.passwordToSaveInBiometric)
      XCTAssertFalse(resetPasswordInKeychainCalled)
    }
  }

  /// Test `recoverWallet` rejects a second call while recovery or restore is
  /// in flight.
  @MainActor func testRecoverWalletInFlightGuard() async {
    let (keyringService, rpcService, walletService) = setupServices()
    let recoverStartedExpectation = expectation(description: "recoverWallet started")
    var pendingCompletion: ((BraveWallet.RecoverWalletResult) -> Void)?
    var recoverWalletCallCount = 0
    keyringService._recoverWallet = { _, _, _, _, completion in
      recoverWalletCallCount += 1
      pendingCompletion = completion
      recoverStartedExpectation.fulfill()
    }
    let store = KeyringStore(
      keyringService: keyringService,
      walletService: walletService,
      rpcService: rpcService,
      keychain: TestableKeychain()
    )

    let firstRecovery = Task { @MainActor in
      await store.recoverWallet(
        words: recoveryWords,
        password: recoveryPassword,
        isLegacyEthSeedFormat: false,
        allowImportedAccountRemoval: false,
        savePasswordForBiometrics: false
      )
    }
    await fulfillment(of: [recoverStartedExpectation], timeout: 1)
    XCTAssertTrue(store.isRecoveringWallet)

    let secondResult = await store.recoverWallet(
      words: recoveryWords,
      password: recoveryPassword,
      isLegacyEthSeedFormat: false,
      allowImportedAccountRemoval: false,
      savePasswordForBiometrics: false
    )
    XCTAssertEqual(secondResult, .internalError)
    XCTAssertEqual(recoverWalletCallCount, 1)

    pendingCompletion?(.success)
    let firstResult = await firstRecovery.value
    XCTAssertEqual(firstResult, .success)
    XCTAssertFalse(store.isRecoveringWallet)

    store.isRestoringWallet = true
    let duringRestoreResult = await store.recoverWallet(
      words: recoveryWords,
      password: recoveryPassword,
      isLegacyEthSeedFormat: false,
      allowImportedAccountRemoval: false,
      savePasswordForBiometrics: false
    )
    XCTAssertEqual(duringRestoreResult, .internalError)
    XCTAssertEqual(recoverWalletCallCount, 1)
  }
}
