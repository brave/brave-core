/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/peek/peek_view.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/time/time.h"
#include "brave/browser/ui/peek/peek_prefs.h"
#include "brave/browser/ui/peek/peek_shields_button.h"
#include "brave/browser/ui/views/view_shadow.h"
#include "brave/components/vector_icons/vector_icons.h"
#include "brave/grit/brave_generated_resources.h"
#include "brave/ui/color/nala/nala_color_id.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ssl/chrome_security_state_util.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/views/page_info/page_info_bubble_specification.h"
#include "chrome/browser/ui/views/page_info/page_info_bubble_view.h"
#include "chrome/browser/ui/views/toolbar/toolbar_ink_drop_util.h"
#include "chrome/grit/generated_resources.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/omnibox/browser/location_bar_model_util.h"
#include "components/prefs/pref_service.h"
#include "components/security_state/core/security_state.h"
#include "components/url_formatter/elide_url.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/cursor/cursor.h"
#include "ui/base/cursor/mojom/cursor_type.mojom-shared.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/compositor/scoped_layer_animation_settings.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/geometry/transform_util.h"
#include "ui/gfx/image/image.h"
#include "ui/strings/grit/ui_strings.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/layout/flex_layout_view.h"
#include "ui/views/style/typography.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace {

constexpr int kToolbarHeight = 40;
constexpr int kToolbarHorizontalPadding = 12;
constexpr int kToolbarSpacing = 8;
constexpr int kFaviconSize = 16;
constexpr int kButtonIconSize = 16;
constexpr int kMinCardInset = 24;
// Fraction of the covered area the card leaves on its left, right and bottom.
// The top is flush with the browser toolbar so the card reads as browser UI
// hanging from it rather than something drawn by the page.
constexpr float kCardInsetRatio = 0.075f;
constexpr float kOpenInitialScale = 0.9f;
// Smallest size the user can resize the card to, if the covered area fits it.
constexpr int kMinCardWidth = 400;
constexpr int kMinCardHeight = 300;
// Width of the resize handles just outside the card's edges. Less than
// `kMinCardInset`, so a handle never covers the whole backdrop margin.
constexpr int kResizeHandleThickness = 8;
constexpr base::TimeDelta kOpenDuration = base::Milliseconds(200);

constexpr int kCardShadowOffsetY = 4;
constexpr int kCardShadowBlurRadius = 24;
constexpr float kCardShadowOpacity = 0.16f;

constexpr int kDividerThickness = 1;

// The top corners stay small so the card still reads as hanging from the
// browser toolbar.
constexpr float kCardTopCornerRadius = 4.f;
constexpr float kCardBottomCornerRadius = 16.f;

gfx::RoundedCornersF GetCardCorners() {
  return gfx::RoundedCornersF(kCardTopCornerRadius, kCardTopCornerRadius,
                              kCardBottomCornerRadius, kCardBottomCornerRadius);
}

// The page sits below the card toolbar, so only its bottom corners are rounded.
gfx::RoundedCornersF GetWebViewCorners() {
  return gfx::RoundedCornersF(0, 0, kCardBottomCornerRadius,
                              kCardBottomCornerRadius);
}

// Styled like the main toolbar's buttons: the same corner radius, icon colors
// and hover and pressed highlights.
std::unique_ptr<views::ImageButton> CreateToolbarButton(
    views::Button::PressedCallback callback,
    const gfx::VectorIcon& icon,
    int message_id) {
  auto button = views::CreateVectorImageButtonWithNativeTheme(
      std::move(callback), icon, kButtonIconSize, kColorToolbarButtonIcon,
      kColorToolbarButtonIconInactive, kColorToolbarButtonIconHovered);
  ConfigureInkDrop(button.get());
  const std::u16string text = l10n_util::GetStringUTF16(message_id);
  button->SetTooltipText(text);
  button->GetViewAccessibility().SetName(text);
  return button;
}

}  // namespace

DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(PeekView, kCardElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(PeekView, kSiteInfoButtonElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(PeekView, kShieldsButtonElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(PeekView, kOpenAsTabButtonElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(PeekView, kSplitViewButtonElementId);
DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(PeekView, kCloseButtonElementId);

PeekView::PeekView(Delegate& delegate,
                   Profile& profile,
                   BrowserWindowInterface& browser)
    : delegate_(delegate), browser_(browser) {
  GetViewAccessibility().SetRole(ax::mojom::Role::kDialog);
  GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_PEEK_ACCESSIBLE_NAME));
  AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));

  // Added first so it sits behind the card. It only gets a layer if the open
  // animation runs; see `AnimateOpen()`.
  scrim_ = AddChildView(std::make_unique<views::View>());
  scrim_->SetBackground(
      views::CreateSolidBackground(nala::kColorDialogsScrimBackground));
  // Clicks fall through to this view, which dismisses Peek.
  scrim_->SetCanProcessEventsWithinSubtree(false);

  pref_change_registrar_.Init(browser.GetProfile()->GetPrefs());
  for (const char* pref :
       {peek::prefs::kCardWidthRatio, peek::prefs::kCardHeightRatio}) {
    pref_change_registrar_.Add(
        pref,
        base::BindRepeating([](PeekView* view) { view->InvalidateLayout(); },
                            base::Unretained(this)));
  }

  card_ = AddChildView(std::make_unique<views::View>());
  // The layer is animated on open and hosts the shadow.
  card_->SetPaintToLayer();
  card_->SetProperty(views::kElementIdentifierKey, kCardElementId);
  card_->SetBackground(views::CreateRoundedRectBackground(
      nala::kColorContainerBackground, GetCardCorners()));
  auto* card_layout =
      card_->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical));
  card_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  // A flex layout so the title and host can shrink below their preferred
  // widths. The buttons keep their size, so they always stay reachable.
  auto* toolbar =
      card_->AddChildView(std::make_unique<views::FlexLayoutView>());
  toolbar->SetOrientation(views::LayoutOrientation::kHorizontal);
  toolbar->SetInteriorMargin(gfx::Insets::VH(0, kToolbarHorizontalPadding));
  toolbar->SetCrossAxisAlignment(views::LayoutAlignment::kCenter);
  toolbar->SetDefault(views::kMarginsKey,
                      gfx::Insets::TLBR(0, 0, 0, kToolbarSpacing));
  toolbar->SetPreferredSize(gfx::Size(0, kToolbarHeight));
  toolbar->SetBackground(views::CreateRoundedRectBackground(
      kColorToolbar, /*top_radius=*/kCardTopCornerRadius,
      /*bottom_radius=*/0.f));

  site_info_button_ = toolbar->AddChildView(CreateToolbarButton(
      base::BindRepeating(&PeekView::ShowPageInfo, base::Unretained(this)),
      kLeoTuneSmallIcon, IDS_TOOLTIP_LOCATION_ICON));
  site_info_button_->SetProperty(views::kElementIdentifierKey,
                                 kSiteInfoButtonElementId);

  favicon_ = toolbar->AddChildView(std::make_unique<views::ImageView>());
  favicon_->SetImageSize(gfx::Size(kFaviconSize, kFaviconSize));

  title_ = toolbar->AddChildView(std::make_unique<views::Label>(
      std::u16string(), views::style::CONTEXT_LABEL,
      views::style::STYLE_BODY_3_MEDIUM));
  title_->SetEnabledColor(nala::kColorTextPrimary);
  title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title_->SetElideBehavior(gfx::ELIDE_TAIL);
  title_->SetAutoColorReadabilityEnabled(false);
  // Labels shrink first, the page-controlled title before the host, which is
  // the only trustworthy origin shown for the Peek page.
  title_->SetProperty(
      views::kFlexBehaviorKey,
      views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToZero,
                               views::MaximumFlexSizeRule::kPreferred)
          .WithOrder(2));

  host_ = toolbar->AddChildView(std::make_unique<views::Label>(
      std::u16string(), views::style::CONTEXT_LABEL,
      views::style::STYLE_BODY_3));
  host_->SetEnabledColor(nala::kColorTextTertiary);
  host_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  host_->SetElideBehavior(gfx::ELIDE_HEAD);
  host_->SetAutoColorReadabilityEnabled(false);
  host_->SetDirectionalityMode(gfx::DirectionalityMode::DIRECTIONALITY_AS_URL);
  host_->SetProperty(
      views::kFlexBehaviorKey,
      views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToZero,
                               views::MaximumFlexSizeRule::kPreferred)
          .WithOrder(1));

  // Pushes the buttons to the trailing edge.
  auto* spacer = toolbar->AddChildView(std::make_unique<views::View>());
  spacer->SetProperty(
      views::kFlexBehaviorKey,
      views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToZero,
                               views::MaximumFlexSizeRule::kUnbounded)
          .WithOrder(3));
  spacer->SetProperty(views::kMarginsKey, gfx::Insets());

  shields_button_ = toolbar->AddChildView(std::make_unique<PeekShieldsButton>(
      *browser.GetProfile()->GetPrefs(),
      base::BindRepeating(&Delegate::OnPeekViewShieldsRequested,
                          base::Unretained(&delegate))));
  shields_button_->SetProperty(views::kElementIdentifierKey,
                               kShieldsButtonElementId);

  open_as_tab_button_ = toolbar->AddChildView(CreateToolbarButton(
      base::BindRepeating(&Delegate::OnPeekViewOpenAsTabRequested,
                          base::Unretained(&delegate)),
      kLeoFullscreenOnIcon, IDS_PEEK_OPEN_AS_TAB));
  open_as_tab_button_->SetProperty(views::kElementIdentifierKey,
                                   kOpenAsTabButtonElementId);
  // The same icon as the split view button in the browser toolbar.
  split_view_button_ = toolbar->AddChildView(CreateToolbarButton(
      base::BindRepeating(&Delegate::OnPeekViewOpenInSplitViewRequested,
                          base::Unretained(&delegate)),
      kLeoBrowserSplitViewVerticalIcon, IDS_PEEK_OPEN_IN_SPLIT_VIEW));
  split_view_button_->SetProperty(views::kElementIdentifierKey,
                                  kSplitViewButtonElementId);
  close_button_ = toolbar->AddChildView(CreateToolbarButton(
      base::BindRepeating(&Delegate::OnPeekViewCloseRequested,
                          base::Unretained(&delegate)),
      kLeoCloseIcon, IDS_APP_CLOSE));
  close_button_->SetProperty(views::kMarginsKey, gfx::Insets());
  close_button_->SetProperty(views::kElementIdentifierKey,
                             kCloseButtonElementId);

  // Spans the full width of the card, between the toolbar and the page. Faint
  // is almost white in the light theme, so it can't be seen against the toolbar
  // and page; subtle is the lightest divider that still shows.
  auto* divider = card_->AddChildView(std::make_unique<views::View>());
  divider->SetPreferredSize(gfx::Size(0, kDividerThickness));
  divider->SetBackground(
      views::CreateSolidBackground(nala::kColorDividerSubtle));

  web_view_ = card_->AddChildView(std::make_unique<views::WebView>(&profile));
  card_layout->SetFlexForView(web_view_, 1);
}

PeekView::~PeekView() = default;

void PeekView::SetWebContents(content::WebContents* contents) {
  shields_button_->SetWebContents(contents);
  web_view_->SetWebContents(contents);
  if (contents) {
    web_view_->holder()->SetNativeViewCornerRadii(GetWebViewCorners());
  }
  UpdateToolbar();
}

void PeekView::UpdateToolbar() {
  content::WebContents* contents = web_view_->web_contents();
  if (!contents) {
    favicon_->SetImage(ui::ImageModel());
    title_->SetText(std::u16string());
    host_->SetText(std::u16string());
    return;
  }

  // Matches the omnibox, which uses the Nala icon for secure pages.
  const security_state::SecurityLevel security_level =
      chrome_security_state::GetSecurityLevel(contents);
  std::unique_ptr<security_state::VisibleSecurityState> security_state =
      chrome_security_state::GetVisibleSecurityState(contents);
  views::SetImageFromVectorIconWithColor(
      site_info_button_,
      security_level == security_state::SECURE
          ? kLeoTuneSmallIcon
          : location_bar_model::GetSecurityVectorIcon(security_level,
                                                      security_state.get()),
      kButtonIconSize,
      views::IconColors(kColorToolbarButtonIcon,
                        kColorToolbarButtonIconInactive,
                        kColorToolbarButtonIconHovered));

  const GURL& url = contents->GetVisibleURL();
  title_->SetText(contents->GetTitle());
  host_->SetText(url_formatter::FormatUrlForSecurityDisplay(
      url, url_formatter::SchemeDisplay::OMIT_HTTP_AND_HTTPS));

  ui::ImageModel favicon;
  if (auto* driver = favicon::ContentFaviconDriver::FromWebContents(contents)) {
    if (gfx::Image image = driver->GetFavicon(); !image.IsEmpty()) {
      favicon = ui::ImageModel::FromImage(image);
    }
  }
  favicon_->SetImage(favicon);
  favicon_->SetVisible(!favicon.IsEmpty());
  shields_button_->UpdateImage();
}

void PeekView::FocusContents() {
  web_view_->RequestFocus();
}

void PeekView::SetCanOpenInSplitView(bool can_open) {
  split_view_button_->SetVisible(can_open);
}

void PeekView::AnimateOpen() {
  if (!gfx::Animation::ShouldRenderRichAnimation()) {
    return;
  }
  // The layer is only needed to animate the opacity.
  scrim_->SetPaintToLayer();
  open_animation_pending_ = true;
  InvalidateLayout();
}

void PeekView::Layout(PassKey) {
  const gfx::Rect bounds = GetLocalBounds();
  const gfx::Size size = GetCardSize(bounds);
  scrim_->SetBoundsRect(bounds);
  // Centered horizontally, with the top attached to the toolbar.
  card_->SetBoundsRect(
      gfx::Rect(bounds.x() + (bounds.width() - size.width()) / 2, bounds.y(),
                size.width(), size.height()));

  if (open_animation_pending_ && !size.IsEmpty()) {
    open_animation_pending_ = false;
    StartCardOpenAnimation();
  }
}

ui::Cursor PeekView::GetCursor(const ui::MouseEvent& event) {
  const ResizeEdges edges =
      resize_ ? resize_->edges : GetResizeEdgesAt(event.location());
  if (edges.bottom && edges.left) {
    return ui::mojom::CursorType::kSouthWestResize;
  }
  if (edges.bottom && edges.right) {
    return ui::mojom::CursorType::kSouthEastResize;
  }
  if (edges.bottom) {
    return ui::mojom::CursorType::kSouthResize;
  }
  if (edges.left || edges.right) {
    return ui::mojom::CursorType::kEastWestResize;
  }
  return views::View::GetCursor(event);
}

bool PeekView::OnMousePressed(const ui::MouseEvent& event) {
  if (const ResizeEdges edges = GetResizeEdgesAt(event.location());
      edges.any() && event.IsOnlyLeftMouseButton()) {
    // Resize from the full size, not a size the open animation is passing.
    // TODO(sko) If layer is animating, snap to the end state.
    const gfx::Size size = GetCardSize(GetLocalBounds());
    resize_ = Resize{.edges = edges,
                     .start_point = event.location(),
                     .start_size = size,
                     .size = size};
    InvalidateLayout();
    return true;
  }
  if (!card_->bounds().Contains(event.location())) {
    delegate_->OnPeekViewCloseRequested();
  }
  return true;
}

bool PeekView::OnMouseDragged(const ui::MouseEvent& event) {
  if (!resize_) {
    return false;
  }
  const gfx::Vector2d delta = event.location() - resize_->start_point;
  gfx::Size size = resize_->start_size;
  // The card stays centered, so each side moves by the drag and the width
  // changes by twice that.
  if (resize_->edges.left) {
    size.Enlarge(-2 * delta.x(), 0);
  } else if (resize_->edges.right) {
    size.Enlarge(2 * delta.x(), 0);
  }
  if (resize_->edges.bottom) {
    size.Enlarge(0, delta.y());
  }
  resize_->size = size;
  InvalidateLayout();
  return true;
}

void PeekView::OnMouseReleased(const ui::MouseEvent& event) {
  EndResize();
}

void PeekView::OnMouseCaptureLost() {
  EndResize();
}

bool PeekView::AcceleratorPressed(const ui::Accelerator& accelerator) {
  if (accelerator.key_code() == ui::VKEY_ESCAPE) {
    delegate_->OnPeekViewCloseRequested();
    return true;
  }
  return false;
}

void PeekView::OnThemeChanged() {
  views::View::OnThemeChanged();

  // `ViewShadow` takes its color at construction, so rebuild it.
  card_shadow_.reset();
  card_shadow_ = std::make_unique<ViewShadow>(
      card_, GetCardCorners(),
      ViewShadow::ShadowParameters{
          .offset_x = 0,
          .offset_y = kCardShadowOffsetY,
          .blur_radius = kCardShadowBlurRadius,
          .shadow_color = SkColorSetA(
              GetColorProvider()->GetColor(nala::kColorSchemesShadow),
              kCardShadowOpacity * SK_AlphaOPAQUE)});
}

PeekView::ResizeEdges PeekView::GetResizeEdgesAt(
    const gfx::Point& point) const {
  const gfx::Rect card = card_->bounds();
  ResizeEdges edges;
  if (point.y() >= card.y() &&
      point.y() < card.bottom() + kResizeHandleThickness) {
    edges.left =
        point.x() >= card.x() - kResizeHandleThickness && point.x() < card.x();
    edges.right = point.x() >= card.right() &&
                  point.x() < card.right() + kResizeHandleThickness;
  }
  edges.bottom = point.y() >= card.bottom() &&
                 point.y() < card.bottom() + kResizeHandleThickness &&
                 point.x() >= card.x() - kResizeHandleThickness &&
                 point.x() < card.right() + kResizeHandleThickness;
  return edges;
}

gfx::Size PeekView::GetCardSize(const gfx::Rect& bounds) const {
  gfx::Size size;
  const PrefService& prefs = *browser_->GetProfile()->GetPrefs();
  const double width_ratio = prefs.GetDouble(peek::prefs::kCardWidthRatio);
  const double height_ratio = prefs.GetDouble(peek::prefs::kCardHeightRatio);
  if (resize_) {
    size = resize_->size;
  } else if (width_ratio > 0 && height_ratio > 0) {
    size = gfx::Size(base::ClampRound(bounds.width() * width_ratio),
                     base::ClampRound(bounds.height() * height_ratio));
  } else {
    const int inset_x = std::max(
        kMinCardInset, static_cast<int>(bounds.width() * kCardInsetRatio));
    const int inset_y = std::max(
        kMinCardInset, static_cast<int>(bounds.height() * kCardInsetRatio));
    size = gfx::Size(bounds.width() - 2 * inset_x, bounds.height() - inset_y);
  }

  // Leave a margin of backdrop to click, and to grab the edges from.
  const int max_width = std::max(0, bounds.width() - 2 * kMinCardInset);
  const int max_height = std::max(0, bounds.height() - kMinCardInset);
  return gfx::Size(
      std::clamp(size.width(), std::min(kMinCardWidth, max_width), max_width),
      std::clamp(size.height(), std::min(kMinCardHeight, max_height),
                 max_height));
}

void PeekView::EndResize() {
  if (!resize_) {
    return;
  }
  const gfx::Rect bounds = GetLocalBounds();
  const gfx::Size size = GetCardSize(bounds);
  resize_.reset();
  if (bounds.IsEmpty()) {
    return;
  }
  // Relative to the covered area, so the size fits other windows too. Saving
  // relayouts every Peek through the pref observer.
  PrefService& prefs = *browser_->GetProfile()->GetPrefs();
  prefs.SetDouble(peek::prefs::kCardWidthRatio,
                  static_cast<double>(size.width()) / bounds.width());
  prefs.SetDouble(peek::prefs::kCardHeightRatio,
                  static_cast<double>(size.height()) / bounds.height());
}

void PeekView::StartCardOpenAnimation() {
  scrim_->layer()->SetOpacity(0);
  {
    ui::ScopedLayerAnimationSettings settings(scrim_->layer()->GetAnimator());
    settings.SetTransitionDuration(kOpenDuration);
    settings.SetTweenType(gfx::Tween::EASE_OUT);
    scrim_->layer()->SetOpacity(1);
  }

  // Scale about the card's top center, keeping the top edge attached to the
  // toolbar. The shadow is a sibling layer, so it needs the same transform.
  const gfx::PointF pivot(card_->layer()->bounds().top_center());
  std::vector<ui::Layer*> layers = {card_->layer()};
  if (card_shadow_) {
    layers.push_back(card_shadow_->shadow_layer());
  }
  for (ui::Layer* layer : layers) {
    const gfx::PointF local_pivot =
        pivot - layer->bounds().origin().OffsetFromOrigin();
    layer->SetTransform(gfx::TransformAboutPivot(
        local_pivot, gfx::Transform::MakeScale(kOpenInitialScale)));
    ui::ScopedLayerAnimationSettings settings(layer->GetAnimator());
    settings.SetTransitionDuration(kOpenDuration);
    settings.SetTweenType(gfx::Tween::EASE_OUT);
    layer->SetTransform(gfx::Transform());
  }
}

void PeekView::ShowPageInfo() {
  content::WebContents* contents = web_view_->web_contents();
  if (!contents) {
    return;
  }
  content::NavigationEntry* entry = contents->GetController().GetVisibleEntry();
  if (!entry || entry->IsInitialEntry()) {
    return;
  }

  // The Peek contents isn't a tab, so page info can't look up its browser.
  std::unique_ptr<PageInfoBubbleSpecification> specification =
      PageInfoBubbleSpecification::Builder(
          views::BubbleAnchor(site_info_button_.get()),
          GetWidget()->GetNativeWindow(), contents, entry->GetVirtualURL())
          .AddGetBrowserCallback(base::BindRepeating(
              [](base::WeakPtr<BrowserWindowInterface> browser,
                 content::WebContents*) { return browser.get(); },
              browser_->GetWeakPtr()))
          .Build();
  views::BubbleDialogDelegateView* bubble =
      PageInfoBubbleView::CreatePageInfoBubble(std::move(specification));
  bubble->GetWidget()->Show();
}

BEGIN_METADATA(PeekView)
END_METADATA
