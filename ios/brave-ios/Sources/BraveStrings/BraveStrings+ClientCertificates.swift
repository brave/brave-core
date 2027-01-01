// swift-format-ignore-file

// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Foundation
@_exported import Strings

extension Strings {
  public struct ClientCertificates {
    public static let settingsTitle = NSLocalizedString(
      "clientCertificates.settingsTitle",
      tableName: "BraveShared",
      bundle: .module,
      value: "Client Certificates",
      comment: "Title of the settings screen listing TLS client certificates the user imported, which websites can ask for to identify the user."
    )
    public static let settingsFooter = NSLocalizedString(
      "clientCertificates.settingsFooter",
      tableName: "BraveShared",
      bundle: .module,
      value: "Some websites ask for a certificate to identify you. Certificates you import are stored on this device only.",
      comment: "Footer explaining what client certificates are, shown below the list of imported certificates."
    )
    public static let emptyState = NSLocalizedString(
      "clientCertificates.emptyState",
      tableName: "BraveShared",
      bundle: .module,
      value: "No certificates",
      comment: "Shown in the client certificates list when the user hasn't imported any."
    )
    public static let importButton = NSLocalizedString(
      "clientCertificates.importButton",
      tableName: "BraveShared",
      bundle: .module,
      value: "Import Certificate…",
      comment: "Button that opens the file picker to import a .p12 or .pfx client certificate file."
    )
    public static let passwordPromptTitle = NSLocalizedString(
      "clientCertificates.passwordPromptTitle",
      tableName: "BraveShared",
      bundle: .module,
      value: "Enter Certificate Password",
      comment: "Title of the prompt asking for the password that protects the certificate file being imported."
    )
    public static let passwordPromptMessage = NSLocalizedString(
      "clientCertificates.passwordPromptMessage",
      tableName: "BraveShared",
      bundle: .module,
      value: "Enter the password for “%@”.",
      comment: "Message of the certificate password prompt. %@ is the file name, for example “work.p12”."
    )
    public static let passwordPlaceholder = NSLocalizedString(
      "clientCertificates.passwordPlaceholder",
      tableName: "BraveShared",
      bundle: .module,
      value: "Password",
      comment: "Placeholder of the certificate file password field."
    )
    public static let importAction = NSLocalizedString(
      "clientCertificates.importAction",
      tableName: "BraveShared",
      bundle: .module,
      value: "Import",
      comment: "Button that confirms the password and imports the certificate file."
    )
    public static let importFailedTitle = NSLocalizedString(
      "clientCertificates.importFailedTitle",
      tableName: "BraveShared",
      bundle: .module,
      value: "Couldn’t Import Certificate",
      comment: "Title of the alert shown when importing a certificate file fails."
    )
    public static let errorWrongPassword = NSLocalizedString(
      "clientCertificates.errorWrongPassword",
      tableName: "BraveShared",
      bundle: .module,
      value: "The password is incorrect.",
      comment: "Import error: the password for the certificate file is wrong."
    )
    public static let errorInvalidFile = NSLocalizedString(
      "clientCertificates.errorInvalidFile",
      tableName: "BraveShared",
      bundle: .module,
      value: "This file isn’t a valid .p12 or .pfx certificate file.",
      comment: "Import error: the chosen file can't be read as a certificate file. .p12 and .pfx are file extensions and shouldn't be translated."
    )
    public static let errorNoIdentity = NSLocalizedString(
      "clientCertificates.errorNoIdentity",
      tableName: "BraveShared",
      bundle: .module,
      value: "This file doesn’t contain a certificate with its private key.",
      comment: "Import error: the certificate file has no certificate paired with a private key, so it can't be used to identify the user."
    )
    public static let errorAlreadyImported = NSLocalizedString(
      "clientCertificates.errorAlreadyImported",
      tableName: "BraveShared",
      bundle: .module,
      value: "This certificate has already been imported.",
      comment: "Import error: the certificate in the file is already in the list."
    )
    public static let errorGeneric = NSLocalizedString(
      "clientCertificates.errorGeneric",
      tableName: "BraveShared",
      bundle: .module,
      value: "Something went wrong. Try again.",
      comment: "Import error: an unexpected error happened while saving the certificate."
    )
    public static let rememberedSitesHeader = NSLocalizedString(
      "clientCertificates.rememberedSitesHeader",
      tableName: "BraveShared",
      bundle: .module,
      value: "Always Used For",
      comment: "Header above the list of websites this certificate is always sent to without asking."
    )
    public static let noRememberedSites = NSLocalizedString(
      "clientCertificates.noRememberedSites",
      tableName: "BraveShared",
      bundle: .module,
      value: "Brave asks each time a website requests this certificate.",
      comment: "Shown on a certificate's details screen when it isn't remembered for any website."
    )
    public static let removeCertificate = NSLocalizedString(
      "clientCertificates.removeCertificate",
      tableName: "BraveShared",
      bundle: .module,
      value: "Remove Certificate",
      comment: "Button that deletes the imported certificate and its private key from this device."
    )
    public static let removeConfirmationMessage = NSLocalizedString(
      "clientCertificates.removeConfirmationMessage",
      tableName: "BraveShared",
      bundle: .module,
      value: "The certificate and its private key will be deleted from this device.",
      comment: "Confirmation message shown before deleting an imported certificate."
    )
    public static let pickerTitle = NSLocalizedString(
      "clientCertificates.pickerTitle",
      tableName: "BraveShared",
      bundle: .module,
      value: "Select a Certificate",
      comment: "Title of the sheet shown when a website asks for a client certificate."
    )
    public static let pickerMessage = NSLocalizedString(
      "clientCertificates.pickerMessage",
      tableName: "BraveShared",
      bundle: .module,
      value: "%@ is asking for a certificate to identify you.",
      comment: "Message on the certificate picker. %@ is the website's host name, for example “intranet.example.com”."
    )
    public static let rememberForSite = NSLocalizedString(
      "clientCertificates.rememberForSite",
      tableName: "BraveShared",
      bundle: .module,
      value: "Always Use for This Website",
      comment: "Toggle on the certificate picker. When on, the chosen certificate is sent to this website without asking again."
    )
    public static let continueWithoutCertificate = NSLocalizedString(
      "clientCertificates.continueWithoutCertificate",
      tableName: "BraveShared",
      bundle: .module,
      value: "Don’t Use a Certificate",
      comment: "Button on the certificate picker that continues loading the website without sending a certificate."
    )
  }
}
