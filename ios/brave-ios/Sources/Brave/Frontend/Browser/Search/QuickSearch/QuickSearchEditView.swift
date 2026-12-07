// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import DesignSystem
import Shared
import Strings
import SwiftUI
import os.log

struct QuickSearchEditView: View {
  private let profile: LegacyBrowserProfile
  private var searchEngines: SearchEngines
  private var onUpdate: (() -> Void)?
  private var onClose: (() -> Void)?

  @State private var items: [QuickSearchItem] = []
  @State private var editMode: EditMode = .inactive
  @State private var isPresentingCustomEngine = false

  init(
    profile: LegacyBrowserProfile,
    onUpdate: (() -> Void)? = nil,
    onClose: (() -> Void)? = nil
  ) {
    self.profile = profile
    self.searchEngines = profile.searchEngines
    self.onUpdate = onUpdate
    self.onClose = onClose
  }

  var body: some View {
    List {
      ForEach(items) { item in
        QuickSearchEditRow(item: item, onUpdate: onUpdate)
          .deleteDisabled(!item.isCustomEngine)
      }
      .onMove(perform: move)
      .onDelete(perform: delete)
    }
    .listStyle(.insetGrouped)
    .contentMargins(.top, 8, for: .scrollContent)
    .listSectionSpacing(.compact)
    .navigationTitle(Strings.quickSearchEngines)
    .navigationBarTitleDisplayMode(.inline)
    .toolbar {
      toolbarContent
    }
    .environment(\.editMode, $editMode)
    .sheet(isPresented: $isPresentingCustomEngine) {
      CustomEngineRepresentable(profile: profile) {
        reload()
        onUpdate?()
      }
    }
    .onAppear {
      reload()
    }
  }

  @ToolbarContentBuilder
  private var toolbarContent: some ToolbarContent {
    if let onClose {
      ToolbarItem(placement: .topBarLeading) {
        Button(Strings.close) {
          onClose()
        }
        .buttonStyle(.borderedProminent)
        .tint(Color(braveSystemName: .textInteractive))
      }
    }
    ToolbarItemGroup(placement: .topBarTrailing) {
      Button {
        withAnimation {
          editMode = editMode.isEditing ? .inactive : .active
        }
      } label: {
        if editMode.isEditing {
          Text(Strings.done)
        } else {
          Label(
            Strings.editQuickSearchEnginesAccessibilityTitle,
            braveSystemImage: "leo.tune"
          )
          .labelStyle(.iconOnly)
        }
      }
      .accessibilityLabel(
        editMode.isEditing ? Strings.done : Strings.editQuickSearchEnginesAccessibilityTitle
      )

      if !editMode.isEditing {
        Button {
          isPresentingCustomEngine = true
        } label: {
          Label(
            Strings.CustomSearchEngine.addCustomSearchEngineAccessibilityTitle,
            braveSystemImage: "leo.plus.add"
          )
          .labelStyle(.iconOnly)
        }
      }
    }
  }

  private func reload() {
    items = QuickSearchItem.quickSearchCatalog(
      from: searchEngines.orderedEngines,
      excludingDefault: nil
    )
    .filter { $0.id != .aiChat }
  }

  private func move(from source: IndexSet, to destination: Int) {
    items.move(fromOffsets: source, toOffset: destination)
    items.persistQuickSearchOrder()
    onUpdate?()
  }

  private func delete(at offsets: IndexSet) {
    let engines = offsets.compactMap { offset -> OpenSearchEngine? in
      guard case .engine(let engine) = items[safe: offset]?.source, engine.isCustomEngine else {
        return nil
      }
      return engine
    }

    Task {
      for engine in engines {
        do {
          try await searchEngines.deleteCustomEngine(engine)
        } catch {
          Logger.module.error("Search Engine Error while deleting: \(error)")
        }
      }
      reload()
      onUpdate?()
    }
  }
}

private struct QuickSearchEditRow: View {
  let item: QuickSearchItem
  var onUpdate: (() -> Void)?

  @State private var isEnabled: Bool

  init(item: QuickSearchItem, onUpdate: (() -> Void)?) {
    self.item = item
    self.onUpdate = onUpdate
    self._isEnabled = State(initialValue: item.id.isQuickSearchEnabled)
  }

  var body: some View {
    HStack(spacing: 12) {
      icon
      VStack(alignment: .leading) {
        Text(item.displayName)
          .foregroundStyle(Color(braveSystemName: .textPrimary))
          .lineLimit(1)
          .minimumScaleFactor(0.5)
        Text(item.displayTemplateHost)
          .font(.footnote)
          .foregroundStyle(Color(braveSystemName: .textSecondary))
          .lineLimit(1)
      }
      Spacer()
      Toggle(item.displayName, isOn: $isEnabled)
        .labelsHidden()
        .tint(Color(braveSystemName: .primitivePrimary40))
        .onChange(of: isEnabled) { _, newValue in
          item.id.setQuickSearchEnabled(newValue)
          onUpdate?()
        }
    }
  }

  @ViewBuilder
  private var icon: some View {
    switch item.id {
    case .braveVertical:
      item.icon
        .font(.title2)
        .foregroundStyle(LinearGradient(braveSystemName: .hero))
    default:
      item.icon
        .resizable()
        .scaledToFit()
        .frame(width: 26, height: 26)
        .clipShape(.rect(cornerRadius: 4, style: .continuous))
    }
  }
}

extension QuickSearchItem {
  fileprivate var isCustomEngine: Bool {
    guard case .engine(let engine) = source else { return false }
    return engine.isCustomEngine
  }
}

private struct CustomEngineRepresentable: UIViewControllerRepresentable {
  let profile: LegacyBrowserProfile
  var onAddSucceed: () -> Void

  func makeUIViewController(context: Context) -> UINavigationController {
    let controller = CustomEngineViewController(profile: profile)
    controller.onAddSucceed = onAddSucceed
    return UINavigationController(rootViewController: controller)
  }

  func updateUIViewController(_ uiViewController: UINavigationController, context: Context) {}
}
