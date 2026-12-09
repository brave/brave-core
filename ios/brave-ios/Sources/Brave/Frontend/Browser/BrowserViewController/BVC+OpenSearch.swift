// Copyright 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import BraveCore
import Favicon
import Fuzi
import Shared
import UIKit
import Web
import WebKit
import os.log

// MARK: - OpenSearch

public struct OpenSearchReference: Codable {
  let reference: String
  let title: String?

  private enum CodingKeys: String, CodingKey {
    case reference = "href"
    case title = "title"
  }
}

/// A search engine described by an OpenSearch description document.
struct OpenSearchDescription {
  static let searchTermsPlaceholder = "{searchTerms}"
  private static let searchType = "text/html"
  private static let suggestType = "application/x-suggestions+json"

  let shortName: String
  let searchTemplate: String
  let suggestTemplate: String?

  init?(data: Data) {
    guard let document = try? XMLDocument(data: data), let root = document.root else {
      return nil
    }

    let shortNames = root.children(tag: "ShortName")
    guard let shortName = shortNames.first?.stringValue, shortNames.count == 1,
      !shortName.isEmpty
    else {
      return nil
    }

    var searchTemplate: String?
    var suggestTemplate: String?
    for url in root.children(tag: "Url") {
      guard let template = url.attributes["template"],
        template.contains(Self.searchTermsPlaceholder)
      else {
        continue
      }
      switch url.attributes["type"] {
      case Self.searchType: searchTemplate = template
      case Self.suggestType: suggestTemplate = template
      default: continue
      }
    }

    guard let searchTemplate else {
      return nil
    }

    self.shortName = shortName
    self.searchTemplate = searchTemplate
    self.suggestTemplate = suggestTemplate
  }
}

// MARK: - OpenSearch Browser Extension

extension BrowserViewController {

  /// Adding Toolbar button over the keyboard for adding Open Search Engine
  /// - Parameter webView: webview triggered open seach engine
  @discardableResult
  func evaluateWebsiteSupportOpenSearchEngine(in tab: some TabState) -> Bool {
    if let openSearchMetaData = tab.pageMetadataHelper?.metadata?.search,
      let url = tab.lastCommittedURL,
      url.isSecureWebPage()
    {
      return updateAddOpenSearchEngine(
        tab.view,
        referenceObject: OpenSearchReference(
          reference: openSearchMetaData.href,
          title: openSearchMetaData.title
        )
      )
    }

    return false
  }

  @discardableResult
  private func updateAddOpenSearchEngine(
    _ webView: UIView,
    referenceObject: OpenSearchReference
  ) -> Bool {
    var supportsAutoAdd = true

    // Add Reference Object as Open Search Engine
    openSearchEngine = referenceObject

    // Open Search guidelines requires Title to be same as Short Name but it is not enforced,
    // thus in case of google.com the title is 'Google Search' and Shortname is 'Google'
    // We are checking referenceURL match to determine searchEngine is added or not
    // In addition we are also checking if there is another engine with same name

    let searchEngineExists: Bool
    if FeatureList.kUseChromiumSearchEngines.enabled {
      searchEngineExists = templateURLExistsForSelectedTab()
    } else {
      searchEngineExists = profile.searchEngines.orderedEngines.contains(where: {
        let nameExists = $0.shortName.lowercased() == referenceObject.title?.lowercased() ?? ""

        if let referenceURL = $0.referenceURL {
          return referenceObject.reference.contains(referenceURL) || nameExists
        }

        return nameExists
      })
    }

    if searchEngineExists {
      self.customSearchEngineButton.action = .disabled
      supportsAutoAdd = false
    } else {
      self.customSearchEngineButton.action = .enabled
      supportsAutoAdd = true
    }

    // This is how we access hidden views in the WKContentView
    // Using the public headers we can find the keyboard accessoryView which is not usually available.
    // Specific values here are from the WKContentView headers.
    // https://github.com/JaviSoto/iOS9-Runtime-Headers/blob/master/Frameworks/WebKit.framework/WKContentView.h
    guard let webContentView = UIView.findSubViewWithFirstResponder(webView) else {
      // In some cases the URL bar can trigger the keyboard notification. In that case the webview isnt the first responder
      // and a search button should not be added.
      return supportsAutoAdd
    }

    if UIDevice.isIpad {
      if customSearchBarButtonItemGroup == nil {
        customSearchBarButtonItemGroup = UIBarButtonItemGroup(
          barButtonItems: [UIBarButtonItem(customView: customSearchEngineButton)],
          representativeItem: nil
        )
      } else {
        webContentView.inputAssistantItem.trailingBarButtonGroups.removeAll(
          where: { $0.barButtonItems.contains(where: { $0.customView != nil }) })
      }

      if let barButtonItemGroup = customSearchBarButtonItemGroup {
        webContentView.inputAssistantItem.trailingBarButtonGroups.append(barButtonItemGroup)
      }
    } else {
      let argumentNextItem: [Any] = ["_n", "extI", "tem"]
      let argumentView: [Any] = ["v", "ie", "w"]

      let valueKeyNextItem = argumentNextItem.compactMap { $0 as? String }.joined()
      let valueKeyView = argumentView.compactMap { $0 as? String }.joined()

      guard let input = webContentView.perform(#selector(getter: UIResponder.inputAccessoryView)),
        let inputView = input.takeUnretainedValue() as? UIInputView,
        let nextButton = inputView.value(forKey: valueKeyNextItem) as? UIBarButtonItem,
        let nextButtonView = nextButton.value(forKey: valueKeyView) as? UIView
      else {
        return supportsAutoAdd
      }

      inputView.addSubview(customSearchEngineButton)

      customSearchEngineButton.snp.remakeConstraints { make in
        make.leading.equalTo(nextButtonView.snp.trailing).offset(20)
        make.width.equalTo(inputView.snp.height)
        make.top.equalTo(nextButtonView.snp.top)
        make.height.equalTo(inputView.snp.height)
      }
    }

    return supportsAutoAdd
  }

  @objc func addCustomSearchEngineForFocusedElement() {
    guard var reference = openSearchEngine?.reference,
      let title = openSearchEngine?.title,
      var url = URL(string: reference)
    else {
      let alert = ThirdPartySearchAlerts.failedToAddThirdPartySearch()
      present(alert, animated: true, completion: nil)
      return
    }

    guard let scheme = tabManager.selectedTab?.lastCommittedURL?.scheme,
      let host = tabManager.selectedTab?.lastCommittedURL?.host
    else {
      Logger.module.error("Selected Tab doesn't have URL")
      return
    }

    while reference.hasPrefix("/") {
      reference.remove(at: reference.startIndex)
    }

    let constructedReferenceURLString = "\(scheme)://\(host)/\(reference)"

    if url.host == nil, let constructedReferenceURL = URL(string: constructedReferenceURLString) {
      url = constructedReferenceURL
    }

    downloadOpenSearchXML(
      url,
      reference: reference,
      title: title,
      favicon: tabManager.selectedTab?.faviconTabHelper?.displayFavicon
    )
  }

  func downloadOpenSearchXML(_ url: URL, reference: String, title: String, favicon: Favicon?) {
    customSearchEngineButton.action = .loading

    let searchEngineIcon = favicon?.image ?? Favicon.defaultImage
    createSearchEngine(url, reference: reference, icon: searchEngineIcon)
  }

  private func createSearchEngine(_ url: URL, reference: String, icon: UIImage) {
    NetworkManager().downloadResource(with: url) { result in
      switch result {
      case .success(let response):
        Task { @MainActor in
          if FeatureList.kUseChromiumSearchEngines.enabled {
            self.addTemplateURL(fromOpenSearchDescription: response.data)
            return
          }

          guard
            let openSearchEngine = await OpenSearchParser(pluginMode: true).parse(
              response.data,
              referenceURL: reference,
              image: icon,
              isCustomEngine: true
            )
          else {
            return
          }

          self.addSearchEngine(openSearchEngine)
        }
      case .failure(let error):
        Logger.module.error("\(error.localizedDescription)")
      }
    }
  }

  /// Whether a search engine already exists for the keyword generated from the selected tab's URL.
  ///
  /// The keyword an engine ends up with is generated from its search URL, which isn't known until
  /// the description document has been parsed, so this is only an approximation used to decide
  /// whether to offer the button. Adding the engine performs the authoritative check.
  private func templateURLExistsForSelectedTab() -> Bool {
    guard let templateURLService = searchTemplateURLService,
      let url = tabManager.selectedTab?.lastCommittedURL
    else {
      return false
    }
    let keyword = TemplateURL.generateKeyword(url)
    return templateURLService.templateURLs.contains { $0.keyword == keyword }
  }

  /// Whether a URL template points at a secure web page, ignoring the search terms placeholder
  private func isSecureTemplate(_ template: String) -> Bool {
    URL(
      string: template.replacingOccurrences(
        of: OpenSearchDescription.searchTermsPlaceholder,
        with: ""
      )
    )?.isSecureWebPage() ?? false
  }

  @MainActor
  private func addTemplateURL(fromOpenSearchDescription data: Data) {
    guard let templateURLService = searchTemplateURLService,
      let description = OpenSearchDescription(data: data),
      // The search URL is also the basis for the engine's keyword and favicon
      let searchURL = URL(
        string: description.searchTemplate.replacingOccurrences(
          of: OpenSearchDescription.searchTermsPlaceholder,
          with: ""
        )
      )
    else {
      present(ThirdPartySearchAlerts.failedToAddThirdPartySearch(), animated: true)
      customSearchEngineButton.action = .enabled
      return
    }

    guard isSecureTemplate(description.searchTemplate) else {
      present(
        ThirdPartySearchAlerts.insecureSearchTemplateURL(
          name: description.shortName,
          searchTemplate: description.searchTemplate
        ),
        animated: true
      )
      return
    }

    if let suggestTemplate = description.suggestTemplate, !isSecureTemplate(suggestTemplate) {
      present(
        ThirdPartySearchAlerts.insecureSearchTemplateURL(
          name: description.shortName,
          searchTemplate: suggestTemplate
        ),
        animated: true
      )
      return
    }

    let keyword = TemplateURL.generateKeyword(searchURL)
    guard !templateURLService.templateURLs.contains(where: { $0.keyword == keyword }) else {
      present(
        ThirdPartySearchAlerts.engineAlreadyExists(name: description.shortName),
        animated: true
      )
      return
    }

    let alert = ThirdPartySearchAlerts.addThirdPartySearchEngine(
      name: description.shortName,
      searchTemplate: description.searchTemplate,
      suggestTemplate: description.suggestTemplate
    ) { [weak self] alertAction in
      guard let self, alertAction.style != .cancel else { return }

      guard
        templateURLService.addTemplateURL(
          shortName: description.shortName,
          keyword: keyword,
          url: description.searchTemplate,
          suggestionsURL: description.suggestTemplate,
          faviconURL: TemplateURL.generateFaviconURL(searchURL)
        ) != nil
      else {
        self.present(ThirdPartySearchAlerts.failedToAddThirdPartySearch(), animated: true)
        self.customSearchEngineButton.action = .enabled
        return
      }

      self.view.endEditing(true)

      let toast = SimpleToast()
      toast.showAlertWithText(
        Strings.CustomSearchEngine.thirdPartySearchEngineAddedToastTitle,
        bottomContainer: self.webViewContainer
      )

      self.customSearchEngineButton.action = .disabled
    }
    present(alert, animated: true)
  }

  private func addSearchEngine(_ engine: OpenSearchEngine) {
    var customEngineAlert: UIAlertController

    // Checking existance of search engine with same name
    if let existingEngine = profile.searchEngines.orderedEngines.first(where: {
      $0.shortName.lowercased() == engine.shortName.lowercased()
    }) {
      customEngineAlert = ThirdPartySearchAlerts.engineAlreadyExists(
        name: existingEngine.displayName
      )
      present(customEngineAlert, animated: true)
      return
    }

    // Checking Search Template is a secure URL
    if let searchTemplateURL = URL(string: engine.searchTemplate),
      !searchTemplateURL.isSecureWebPage()
    {
      customEngineAlert = ThirdPartySearchAlerts.insecureSearchTemplateURL(
        name: engine.displayName,
        searchTemplate: engine.searchTemplate
      )
      present(customEngineAlert, animated: true)
      return
    }

    // Checking Suggest Template is a secure URL
    if let suggestTemplate = engine.suggestTemplate,
      let suggestTemplateURL = URL(string: suggestTemplate), !suggestTemplateURL.isSecureWebPage()
    {
      customEngineAlert = ThirdPartySearchAlerts.insecureSearchTemplateURL(
        name: engine.displayName,
        searchTemplate: suggestTemplate
      )
      present(customEngineAlert, animated: true)
      return
    }

    customEngineAlert = ThirdPartySearchAlerts.addThirdPartySearchEngine(
      name: engine.displayName,
      searchTemplate: engine.searchTemplate,
      suggestTemplate: engine.suggestTemplate
    ) { alertAction in
      if alertAction.style == .cancel {
        return
      }

      Task { @MainActor in
        do {
          try await self.profile.searchEngines.addSearchEngine(engine)
          self.view.endEditing(true)

          let toast = SimpleToast()
          toast.showAlertWithText(
            Strings.CustomSearchEngine.thirdPartySearchEngineAddedToastTitle,
            bottomContainer: self.webViewContainer
          )

          self.customSearchEngineButton.action = .disabled
        } catch {
          let alert = ThirdPartySearchAlerts.failedToAddThirdPartySearch()
          self.present(alert, animated: true) {
            self.customSearchEngineButton.action = .enabled
          }
        }
      }
    }
    present(customEngineAlert, animated: true)
  }
}
