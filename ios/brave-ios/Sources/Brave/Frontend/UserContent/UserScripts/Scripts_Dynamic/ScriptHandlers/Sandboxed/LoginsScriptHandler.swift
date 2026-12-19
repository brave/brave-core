// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import BraveShared
import Foundation
import Preferences
import Shared
import Web
import WebKit
import os.log

class LoginsScriptHandler: TabContentScript {
  private let passwordAPI: BravePasswordAPI

  private var snackBar: SnackBar?

  required init(passwordAPI: BravePasswordAPI) {
    self.passwordAPI = passwordAPI
  }

  static let scriptName = "LoginsScript"
  static let scriptId = UUID().uuidString
  static let scriptSandbox: WKContentWorld = .defaultClient
  static let messageHandlerName = "loginsScriptMessageHandler"
  static let userScript: WKUserScript? = nil

  func tab(
    _ tab: some TabState,
    receivedScriptMessage message: WKScriptMessage,
    replyHandler: @escaping (Any?, String?) -> Void
  ) {
    defer { replyHandler(nil, nil) }
    if !verifyMessage(message: message, securityToken: UserScriptManager.securityToken) {
      assertionFailure("Missing required security token.")
      return
    }

    guard let body = message.body as? [String: AnyObject] else {
      return
    }

    guard let res = body["data"] as? [String: AnyObject] else { return }
    guard let type = res["type"] as? String else { return }

    // Check to see that we're in the foreground before trying to check the logins. We want to
    // make sure we don't try accessing the logins database while we're backgrounded to avoid
    // the system from terminating our app due to background disk access.
    //
    // See https://bugzilla.mozilla.org/show_bug.cgi?id=1307822 for details.
    guard UIApplication.shared.applicationState == .active else {
      return
    }

    // We don't use the WKWebView's URL since the page can spoof the URL by using document.location
    // right before requesting login data. See bug 1194567 for more context.
    if let url = message.frameInfo.request.url {
      // The frame's document URL does not reflect its actual security origin. Documents served
      // with `Content-Security-Policy: sandbox` (or loaded in sandboxed iframes) run in an opaque
      // origin and must not be treated as the site that served them, so only handle messages from
      // frames whose security origin matches the document URL's origin.
      let frameOrigin = URLOrigin(wkSecurityOrigin: message.frameInfo.securityOrigin)
      guard !frameOrigin.isOpaque, frameOrigin == url.origin else {
        return
      }
      // Since responses go to the main frame, make sure we only listen for main frame requests
      // to avoid XSS attacks.
      if type == "request" {
        passwordAPI.getSavedLogins(for: url, formScheme: .typeHtml) { [weak self] logins in
          guard let self = self else { return }

          if let requestId = res["requestId"] as? String {
            self.autoFillRequestedCredentials(
              formSubmitURL: res["formSubmitURL"] as? String ?? "",
              logins: logins,
              requestId: requestId,
              frameInfo: message.frameInfo,
              tab: tab
            )
          }
        }
      } else if type == "submit" {
        if Preferences.General.saveLogins.value {
          tab.logins?.updateOrSaveCredentials(for: url, script: res, tab: tab)
        }
      }
    }
  }

  private func autoFillRequestedCredentials(
    formSubmitURL: String,
    logins: [PasswordForm],
    requestId: String,
    frameInfo: WKFrameInfo,
    tab: some TabState
  ) {
    let securityOrigin = frameInfo.securityOrigin

    var jsonObj = [String: Any]()
    jsonObj["requestId"] = requestId
    jsonObj["name"] = "RemoteLogins:loginsFound"
    jsonObj["logins"] = logins.compactMap { loginData -> [String: String]? in
      if frameInfo.isMainFrame {
        return loginData.toDict(formSubmitURL: formSubmitURL)
      }

      // Check for current tab has a url to begin with
      // and the frame is not modified
      guard let currentURL = tab.lastCommittedURL,
        LoginsScriptHandler.checkIsSameFrame(
          url: currentURL,
          frameScheme: securityOrigin.protocol,
          frameHost: securityOrigin.host,
          framePort: securityOrigin.port
        )
      else {
        return nil
      }

      // If it is not the main frame, return username only, but no password!
      // Chromium does the same on iOS.
      // Firefox does NOT support third-party frames or iFrames.
      if let updatedLogin = loginData.copy() as? PasswordForm {
        updatedLogin.update(loginData.usernameValue, passwordValue: "")

        return updatedLogin.toDict(formSubmitURL: formSubmitURL)
      }

      return nil
    }

    guard let json = try? JSONSerialization.data(withJSONObject: jsonObj),
      let jsonString = String(data: json, encoding: .utf8)
    else {
      return
    }

    tab.evaluateJavaScript(
      functionName: "window.__firefox__.logins.inject",
      args: [jsonString],
      contentWorld: LoginsScriptHandler.scriptSandbox,
      escapeArgs: false
    ) { (object, error) -> Void in
      if let error = error {
        Logger.module.error("\(error.localizedDescription, privacy: .public)")
      }
    }
  }
}

extension LoginsScriptHandler {

  /// Helper method for checking if frame security origin elements are same as url from the webview
  /// - Parameters:
  ///   - url: url of the webview / tab
  ///   - frameScheme: Scheme of frameInfo
  ///   - frameHost: Host of frameInfo
  ///   - framePort: Port of frameInfo
  /// - Returns: Boolean indicating url and frameInfo has same elements
  static func checkIsSameFrame(
    url: URL,
    frameScheme: String,
    frameHost: String,
    framePort: Int
  ) -> Bool {
    // Prevent XSS on non main frame
    // Check the frame origin host belongs to the same security origin host
    guard let currentHost = url.host, !currentHost.isEmpty, currentHost == frameHost else {
      return false
    }

    // Check port for frame origin exists
    // and belongs to the same security origin port
    if let currentPort = url.port, currentPort != framePort {
      return false
    }

    if url.port == nil, framePort != 0 {
      return false
    }

    // Check scheme exists for frame origin
    // and belongs to the same security origin protocol
    if let currentScheme = url.scheme, currentScheme != frameScheme {
      return false
    }

    return true
  }
}
