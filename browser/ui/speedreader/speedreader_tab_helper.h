/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_SPEEDREADER_SPEEDREADER_TAB_HELPER_H_
#define BRAVE_BROWSER_UI_SPEEDREADER_SPEEDREADER_TAB_HELPER_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "brave/browser/speedreader/page_distiller.h"
#include "brave/components/speedreader/common/speedreader.mojom.h"
#include "brave/components/speedreader/common/speedreader_toolbar.mojom.h"
#include "brave/components/speedreader/speedreader_delegate.h"
#include "brave/components/speedreader/speedreader_service.h"
#include "brave/components/speedreader/speedreader_util.h"
#include "brave/components/speedreader/tts_player.h"
#include "chrome/browser/ui/tabs/contents_observing_tab_feature.h"
#include "components/web_distiller/content/browser/distillable_page_utils.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "url/gurl.h"

namespace content {
class NavigationHandle;
class WebContents;
}  // namespace content

#if BUILDFLAG(IS_ANDROID)
namespace tabs {
class TabInterface;
}  // namespace tabs

namespace ui {
class ViewAndroid;
}
#endif

namespace speedreader {

class SpeedreaderBubbleView;

enum class SpeedreaderBubbleLocation : int {
  kLocationBar,
  kToolbar,
};

// Determines if speedreader should be active for a given top-level navigation.
// Distills the page shown in a tab. Owned by BraveTabFeatures.
class SpeedreaderTabHelper : public tabs::ContentsObservingTabFeature,
                             public PageDistiller,
                             public SpeedreaderDelegate,
                             public mojom::SpeedreaderHost,
                             public SpeedreaderService::Observer,
                             public web_distiller::DistillabilityObserver,
                             public speedreader::TtsPlayer::Observer {
 public:
  struct Observer : public base::CheckedObserver {
    ~Observer() override = default;

    virtual void OnTuneBubbleClosed() {}
    virtual void OnContentsReady() {}

    // Called whenever the tab's distill state may have changed, so observers
    // can refresh anything derived from `PageDistillState()`.
    virtual void OnDistillStateUpdated() {}
  };

  DECLARE_USER_DATA(SpeedreaderTabHelper);

  static SpeedreaderTabHelper* From(tabs::TabInterface* tab);

  // Returns nullptr when Speedreader is disabled or unavailable.
  static std::unique_ptr<SpeedreaderTabHelper> MaybeCreate(
      tabs::TabInterface& tab);

  SpeedreaderTabHelper(tabs::TabInterface& tab,
                       SpeedreaderService& speedreader_service,
                       SpeedreaderRewriterService* rewriter_service);
  ~SpeedreaderTabHelper() override;

  SpeedreaderTabHelper(const SpeedreaderTabHelper&) = delete;
  SpeedreaderTabHelper& operator=(SpeedreaderTabHelper&) = delete;

  // Provides endpoint for renderer to call browser's fucntion. (f.e
  // OnShowOriginalPage)
  static void BindSpeedreaderHost(
      mojo::PendingAssociatedReceiver<mojom::SpeedreaderHost> receiver,
      content::RenderFrameHost* rfh);

  static PageDistiller* GetPageDistiller(content::WebContents* contents);

  base::WeakPtr<SpeedreaderTabHelper> GetWeakPtr();

  // In Speedreader mode shows bubble. In Reader mode toggles state.
  void ProcessIconClick();

  DistillState PageDistillState() const { return distill_state_; }

  // Sets the distill state directly, bypassing the state machine that
  // Transit() normally enforces (e.g. ViewOriginal -> Distilling ->
  // Distilled), navigation, and the real distillation pipeline. For unit
  // tests only.
  void SetDistillStateForTesting(const DistillState& state) {
    distill_state_ = state;
    UpdateUI();
  }

  // returns nullptr if no bubble currently shown
  SpeedreaderBubbleView* speedreader_bubble_view() const;

  // Displays speedreader information
  void ShowSpeedreaderBubble(SpeedreaderBubbleLocation location);

  // Hides speedreader information
  void HideSpeedreaderBubble();

  // Handler for when the bubble is dismissed.
  void OnBubbleClosed();

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // mojom::SpeedreaderHost:
  void OnShowOriginalPage() override;
  void OnTtsPlayPause(int index) override;

  void OnToolbarStateChanged(mojom::MainButtonType button);

 private:
  // Stops observing the services and the contents, and hides the bubble.
  void StopObserving();

  void BindReceiver(
      mojo::PendingAssociatedReceiver<mojom::SpeedreaderHost> receiver);

  bool MaybeUpdateCachedState(content::NavigationHandle* handle);

  void ClearPersistedData();
  void ReloadContents();

  // Applies the distill state & updates UI for the navigation.
  void ProcessNavigation(content::NavigationHandle* navigation_handle,
                         bool finish_navigation = false);

  // Updates UI if the tab is visible.
  void UpdateUI();

  // content::WebContentsObserver:
  void ReadyToCommitNavigation(
      content::NavigationHandle* navigation_handle) override;
  void DidStartNavigation(
      content::NavigationHandle* navigation_handle) override;
  void DidRedirectNavigation(
      content::NavigationHandle* navigation_handle) override;
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;
  void DidStopLoading() override;
  void DOMContentLoaded(content::RenderFrameHost* render_frame_host) override;
  void OnVisibilityChanged(content::Visibility visibility) override;

  // tabs::ContentsObservingTabFeature:
  void OnDiscardContents(tabs::TabInterface* tab,
                         content::WebContents* old_contents,
                         content::WebContents* new_contents) override;

  // SpeedreaderDelegate:
  bool IsPageDistillationAllowed() override;
  bool IsPageContentFor(int64_t navigation_id, const GURL& url) override;
  std::string TakePageContent() override;
  void OnDistillComplete(DistillationResult result) override;
  void OnDistilledDocumentSent() override;

  // speedreader::TtsPlayer::Observer:
  void OnReadingStart(content::WebContents* web_contents) override;
  void OnReadingStop(content::WebContents* web_contents) override;
  void OnReadingProgress(content::WebContents* web_contents,
                         int paragraph_index,
                         int char_index,
                         int length) override;

  // SpeedreaderService::Observer:
  void OnSiteEnableSettingChanged(content::WebContents* site,
                                  bool enabled_on_site) override;
  void OnAllSitesEnableSettingChanged(bool enabled_on_all_sites) override;
  void OnAppearanceSettingsChanged(
      const mojom::AppearanceSettings& view_settings) override;

  // web_distiller::DistillabilityObserver:
  void OnResult(const web_distiller::DistillabilityResult& result) override;

  void SetDocumentAttribute(const std::string& attribute,
                            const std::string& value);

  void OnGetDocumentSource(bool success, std::string html);

  void DropSingleShowContent();

  void TransitStateTo(const DistillState& desired_state,
                      bool no_reload = false);

#if BUILDFLAG(IS_ANDROID)
  friend class ui::ViewAndroid;
  // Non-JNI equivalent of ui::EventForwarder::OnGestureEvent
  bool SendGestureEvent(ui::ViewAndroid* view,
                        int type,
                        int64_t time_ms,
                        float scale);
#endif
  bool is_visible_ = false;

  std::string single_show_content_;
  GURL single_show_content_url_;
  // Set when Speedreader has requested the reload which shows the content and
  // the reload hasn't started yet.
  bool single_show_content_reload_pending_ = false;
  // The reload the content is bound to, once it has started.
  std::optional<int64_t> single_show_content_navigation_id_;

  DistillState distill_state_{ViewOriginal()};

  raw_ref<SpeedreaderService> speedreader_service_;

  const raw_ptr<SpeedreaderRewriterService> rewriter_service_ =
      nullptr;  // NOT OWNED

  raw_ptr<SpeedreaderBubbleView> speedreader_bubble_ = nullptr;

  mojo::AssociatedReceiver<mojom::SpeedreaderHost> receiver_{this};

  base::ScopedObservation<speedreader::TtsPlayer,
                          speedreader::TtsPlayer::Observer>
      tts_player_observation_{this};

  base::ScopedObservation<SpeedreaderService, SpeedreaderService::Observer>
      speedreader_service_observation_{this};

  base::ObserverList<Observer> observers_;

  ui::ScopedUnownedUserData<SpeedreaderTabHelper> scoped_unowned_user_data_;

  base::WeakPtrFactory<SpeedreaderTabHelper> weak_factory_{this};
};

}  // namespace speedreader

#endif  // BRAVE_BROWSER_UI_SPEEDREADER_SPEEDREADER_TAB_HELPER_H_
