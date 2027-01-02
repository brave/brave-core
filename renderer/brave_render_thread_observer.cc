/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/renderer/brave_render_thread_observer.h"

#include <optional>
#include <utility>

#include "base/no_destructor.h"
#include "brave/components/brave_shields/core/common/content_hash_size_filter.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_registry.h"

namespace {

using SizeFilterMemory = brave_shields::ContentHashSizeFilter::Memory;

std::optional<SizeFilterMemory::ReadOnlyMapping>& GetSizeFilter() {
  static base::NoDestructor<std::optional<SizeFilterMemory::ReadOnlyMapping>>
      mapping;
  return *mapping;
}

brave::mojom::DynamicParams* GetDynamicConfigParams() {
  static brave::mojom::DynamicParams dynamic_params;
  return &dynamic_params;
}

}  // namespace

BraveRenderThreadObserver::BraveRenderThreadObserver() = default;

BraveRenderThreadObserver::~BraveRenderThreadObserver() = default;

// static
const brave::mojom::DynamicParams&
BraveRenderThreadObserver::GetDynamicParams() {
  return *GetDynamicConfigParams();
}

// static
bool BraveRenderThreadObserver::ContentHashMayMatchSize(uint64_t size) {
  const auto& filter = GetSizeFilter();
  return !filter || filter->ReadOnlyRef().MayMatch(size);
}

// static
bool BraveRenderThreadObserver::ContentHashMayMatchPrefix(
    std::string_view body) {
  const auto& filter = GetSizeFilter();
  return !filter || filter->ReadOnlyRef().MayMatchPrefix(body);
}

void BraveRenderThreadObserver::RegisterMojoInterfaces(
    blink::AssociatedInterfaceRegistry* associated_interfaces) {
  associated_interfaces->AddInterface<brave::mojom::BraveRendererConfiguration>(
      base::BindRepeating(
          &BraveRenderThreadObserver::OnRendererConfigurationAssociatedRequest,
          base::Unretained(this)));
}

void BraveRenderThreadObserver::UnregisterMojoInterfaces(
    blink::AssociatedInterfaceRegistry* associated_interfaces) {
  associated_interfaces->RemoveInterface(
      brave::mojom::BraveRendererConfiguration::Name_);
}

void BraveRenderThreadObserver::OnRendererConfigurationAssociatedRequest(
    mojo::PendingAssociatedReceiver<brave::mojom::BraveRendererConfiguration>
        receiver) {
  renderer_configuration_receivers_.Add(this, std::move(receiver));
}

void BraveRenderThreadObserver::SetInitialConfiguration(
    bool is_tor_process,
    bool is_brave_wallet_available,
    bool is_backup_results_process) {
  is_tor_process_ = is_tor_process;
  is_backup_results_process_ = is_backup_results_process;
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  is_brave_wallet_available_ = is_brave_wallet_available;
#endif
}

void BraveRenderThreadObserver::SetConfiguration(
    brave::mojom::DynamicParamsPtr params,
    base::ReadOnlySharedMemoryRegion size_filter) {
  GetSizeFilter().reset();
  if (size_filter.IsValid() &&
      size_filter.GetSize() == sizeof(brave_shields::ContentHashSizeFilter)) {
    GetSizeFilter() =
        SizeFilterMemory::MapReadOnlyRegion(std::move(size_filter));
  }
  *GetDynamicConfigParams() = std::move(*params);
}

bool BraveRenderThreadObserver::IsOnionAllowed() const {
  return is_tor_process_;
}

bool BraveRenderThreadObserver::IsBackupResultsProcess() const {
  return is_backup_results_process_;
}

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
bool BraveRenderThreadObserver::IsBraveWalletAvailable() const {
  return is_brave_wallet_available_;
}
#endif
