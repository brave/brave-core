// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveStrings
import CertificateUtilities
import DesignSystem
import SwiftUI

/// Asks which imported certificate to send to a website that requested one.
struct ClientCertificatePickerView: View {
  let host: String
  let certificates: [ClientCertificate]
  /// False in private tabs, where a choice is never remembered.
  let allowsRemembering: Bool
  /// Called with the chosen certificate, or nil to continue without one. It is called again when
  /// the sheet disappears, so callers must only act on the first call.
  let onCompletion: (_ certificate: ClientCertificate?, _ remember: Bool) -> Void

  @State private var remember = false

  var body: some View {
    NavigationStack {
      List {
        Section {
          ForEach(certificates) { certificate in
            Button {
              onCompletion(certificate, allowsRemembering && remember)
            } label: {
              Label {
                Text(certificate.name)
                  .foregroundStyle(Color(braveSystemName: .textPrimary))
              } icon: {
                Image(braveSystemName: "leo.certificate.valid")
              }
            }
          }
        } header: {
          Text(String(format: Strings.ClientCertificates.pickerMessage, host))
            .textCase(nil)
        }

        if allowsRemembering {
          Section {
            Toggle(Strings.ClientCertificates.rememberForSite, isOn: $remember)
              .tint(Color(braveSystemName: .primitivePrimary40))
          }
        }

        Section {
          Button(Strings.ClientCertificates.continueWithoutCertificate) {
            onCompletion(nil, false)
          }
        }
      }
      .listStyle(.insetGrouped)
      .navigationTitle(Strings.ClientCertificates.pickerTitle)
      .navigationBarTitleDisplayMode(.inline)
    }
    // Swiping the sheet away continues without a certificate.
    .onDisappear {
      onCompletion(nil, false)
    }
  }
}
