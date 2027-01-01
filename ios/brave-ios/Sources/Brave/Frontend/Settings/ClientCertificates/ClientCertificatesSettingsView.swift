// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveStrings
import BraveUI
import CertificateUtilities
import DesignSystem
import Shared
import SwiftUI
import UniformTypeIdentifiers

@Observable
@MainActor
final class ClientCertificatesSettingsViewModel {
  private let store: ClientCertificateStore
  private(set) var certificates: [ClientCertificate] = []

  init(store: ClientCertificateStore) {
    self.store = store
    reload()
  }

  func reload() {
    certificates = store.certificates
  }

  func importPKCS12(_ data: Data, password: String) throws(ClientCertificateImportError) {
    defer { reload() }
    try store.importPKCS12(data, password: password)
  }

  func remove(_ certificate: ClientCertificate) {
    store.remove(certificate)
    reload()
  }

  func rememberedSites(for certificate: ClientCertificate) -> [String] {
    store.rememberedSites(for: certificate)
  }

  func forgetSite(_ site: String) {
    store.forgetSite(site)
  }
}

extension ClientCertificateImportError {
  var localizedMessage: String {
    switch self {
    case .wrongPassword: return Strings.ClientCertificates.errorWrongPassword
    case .invalidFile: return Strings.ClientCertificates.errorInvalidFile
    case .noIdentity: return Strings.ClientCertificates.errorNoIdentity
    case .alreadyImported: return Strings.ClientCertificates.errorAlreadyImported
    case .keychain: return Strings.ClientCertificates.errorGeneric
    }
  }
}

struct ClientCertificatesSettingsView: View {
  var viewModel: ClientCertificatesSettingsViewModel

  @State private var isShowingFileImporter = false
  @State private var pendingFile: (name: String, data: Data)?
  @State private var isShowingPasswordPrompt = false
  @State private var password = ""
  @State private var importError: ClientCertificateImportError?
  @State private var isShowingImportError = false

  var body: some View {
    Form {
      Section {
        if viewModel.certificates.isEmpty {
          Text(Strings.ClientCertificates.emptyState)
            .foregroundStyle(Color(braveSystemName: .textSecondary))
        }
        ForEach(viewModel.certificates) { certificate in
          NavigationLink {
            ClientCertificateDetailView(viewModel: viewModel, certificate: certificate)
          } label: {
            Label {
              Text(certificate.name)
            } icon: {
              Image(braveSystemName: "leo.certificate.valid")
            }
          }
        }
        .onDelete { offsets in
          offsets.map { viewModel.certificates[$0] }.forEach(viewModel.remove)
        }
      } footer: {
        Text(Strings.ClientCertificates.settingsFooter)
      }

      Section {
        Button {
          isShowingFileImporter = true
        } label: {
          Label {
            Text(Strings.ClientCertificates.importButton)
          } icon: {
            Image(braveSystemName: "leo.import.arrow")
          }
        }
      }
    }
    .listStyle(.insetGrouped)
    .navigationTitle(Strings.ClientCertificates.settingsTitle)
    .fileImporter(isPresented: $isShowingFileImporter, allowedContentTypes: [.pkcs12]) { result in
      guard case .success(let url) = result else { return }
      let didStartAccessing = url.startAccessingSecurityScopedResource()
      defer { if didStartAccessing { url.stopAccessingSecurityScopedResource() } }
      guard let data = try? Data(contentsOf: url) else {
        showImportError(.invalidFile)
        return
      }
      pendingFile = (url.lastPathComponent, data)
      password = ""
      isShowingPasswordPrompt = true
    }
    .alert(Strings.ClientCertificates.passwordPromptTitle, isPresented: $isShowingPasswordPrompt) {
      SecureField(Strings.ClientCertificates.passwordPlaceholder, text: $password)
      Button(Strings.ClientCertificates.importAction) {
        importPendingFile()
      }
      Button(Strings.cancelButtonTitle, role: .cancel) {
        clearPendingImport()
      }
    } message: {
      let fileName = pendingFile?.name ?? ""
      Text(String(format: Strings.ClientCertificates.passwordPromptMessage, fileName))
    }
    .alert(Strings.ClientCertificates.importFailedTitle, isPresented: $isShowingImportError) {
      Button(Strings.OKString, role: .cancel) {}
    } message: {
      Text(importError?.localizedMessage ?? "")
    }
  }

  private func importPendingFile() {
    guard let pendingFile else { return }
    do {
      try viewModel.importPKCS12(pendingFile.data, password: password)
    } catch {
      showImportError(error)
    }
    clearPendingImport()
  }

  private func clearPendingImport() {
    pendingFile = nil
    password = ""
  }

  private func showImportError(_ error: ClientCertificateImportError) {
    importError = error
    isShowingImportError = true
  }
}

private struct ClientCertificateDetailView: View {
  var viewModel: ClientCertificatesSettingsViewModel
  let certificate: ClientCertificate

  @State private var rememberedSites: [String] = []
  @State private var isShowingRemoveConfirmation = false
  @Environment(\.dismiss) private var dismiss

  var body: some View {
    Form {
      Section {
        if rememberedSites.isEmpty {
          Text(Strings.ClientCertificates.noRememberedSites)
            .foregroundStyle(Color(braveSystemName: .textSecondary))
        }
        ForEach(rememberedSites, id: \.self) { site in
          Text(site)
        }
        .onDelete { offsets in
          offsets.map { rememberedSites[$0] }.forEach(viewModel.forgetSite)
          rememberedSites = viewModel.rememberedSites(for: certificate)
        }
      } header: {
        Text(Strings.ClientCertificates.rememberedSitesHeader)
      }

      Section {
        Button(role: .destructive) {
          isShowingRemoveConfirmation = true
        } label: {
          Text(Strings.ClientCertificates.removeCertificate)
        }
      }
    }
    .listStyle(.insetGrouped)
    .navigationTitle(certificate.name)
    .onAppear {
      rememberedSites = viewModel.rememberedSites(for: certificate)
    }
    .confirmationDialog(
      Strings.ClientCertificates.removeCertificate,
      isPresented: $isShowingRemoveConfirmation,
      titleVisibility: .visible
    ) {
      Button(Strings.ClientCertificates.removeCertificate, role: .destructive) {
        viewModel.remove(certificate)
        dismiss()
      }
    } message: {
      Text(Strings.ClientCertificates.removeConfirmationMessage)
    }
  }
}
