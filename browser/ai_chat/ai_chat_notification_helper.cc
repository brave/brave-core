// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/ai_chat_notification_helper.h"

#include <iterator>
#include <memory>
#include <string>

#include "base/notreached.h"
#include "base/strings/strcat.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/vector_icons/vector_icons.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/notifications/notification_display_service.h"
#include "chrome/browser/notifications/notification_display_service_factory.h"
#include "chrome/browser/notifications/notification_handler.h"
#include "chrome/browser/profiles/profile.h"
#include "components/grit/brave_components_strings.h"
#include "third_party/skia/include/core/SkBlendMode.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPoint.h"
#include "third_party/skia/include/core/SkTileMode.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/canvas_image_source.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/message_center/public/cpp/notification.h"
#include "ui/message_center/public/cpp/notification_types.h"
#include "ui/message_center/public/cpp/notifier_id.h"
#include "url/gurl.h"

namespace ai_chat {

namespace {

constexpr char kAIChatNotifierId[] = "brave.ai_chat";

// Every platform gets the logo padded to 36 of 48 DIPs. macOS scales the image
// into a 32pt slot, which draws the logo at 24pt.
constexpr int kIconImageSize = 48;
constexpr int kIconSize = 36;

// Nala's --leo-gradient-icons-active at 321.5deg; Nala has no Skia gradients.
constexpr SkPoint kGradientPoints[] = {{39.74f, 43.79f}, {8.26f, 4.21f}};
constexpr SkColor4f kGradientColors[] = {{0.9804f, 0.4471f, 0.3137f, 1},
                                         {1, 0.0941f, 0.5765f, 1},
                                         {0.6549f, 0.5412f, 1, 1}};
constexpr SkScalar kGradientPositions[] = {0.03f, 0.40f, 0.99f};

class AIChatNotificationIconSource : public gfx::CanvasImageSource {
 public:
  AIChatNotificationIconSource()
      : gfx::CanvasImageSource(gfx::Size(kIconImageSize, kIconImageSize)) {}

  void Draw(gfx::Canvas* canvas) override {
    const gfx::Rect icon_bounds(size());
    gfx::Rect logo_bounds = icon_bounds;
    logo_bounds.ClampToCenteredSize(gfx::Size(kIconSize, kIconSize));

    canvas->Save();
    canvas->Translate(logo_bounds.OffsetFromOrigin());
    gfx::PaintVectorIcon(canvas, kLeoSocialLeoFaviconFullheightColorIcon,
                         kIconSize, SK_ColorBLACK);
    canvas->Restore();

    cc::PaintFlags flags;
    flags.setBlendMode(SkBlendMode::kSrcIn);
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        kGradientPoints, kGradientColors, kGradientPositions,
        std::size(kGradientColors), SkTileMode::kClamp));
    canvas->DrawRect(icon_bounds, flags);
  }
};

std::string GetAIChatNotificationId(const std::string& conversation_uuid) {
  return base::StrCat({kAIChatNotificationIdPrefix, conversation_uuid});
}

int GetMessageId(mojom::ConversationGenerationState state) {
  switch (state) {
    case mojom::ConversationGenerationState::kAwaitingPermission:
      return IDS_AI_CHAT_NOTIFICATION_BODY_NEEDS_APPROVAL;
    case mojom::ConversationGenerationState::kFailed:
      return IDS_AI_CHAT_NOTIFICATION_BODY_FAILED;
    case mojom::ConversationGenerationState::kCompletedNotViewed:
    case mojom::ConversationGenerationState::kAwaitingUserReply:
      return IDS_AI_CHAT_NOTIFICATION_BODY;
    case mojom::ConversationGenerationState::kGenerating:
      NOTREACHED();
  }
}

}  // namespace

AIChatNotificationHelper::AIChatNotificationHelper(Profile* profile)
    : profile_(profile) {}

AIChatNotificationHelper::~AIChatNotificationHelper() = default;

void AIChatNotificationHelper::ShowCompletionNotification(
    const std::string& conversation_uuid,
    const std::u16string& conversation_title,
    mojom::ConversationGenerationState state) {
  auto* display_service =
      NotificationDisplayServiceFactory::GetForProfile(profile_);
  if (!display_service) {
    return;
  }

  const std::string notification_id =
      GetAIChatNotificationId(conversation_uuid);

  const std::u16string title =
      conversation_title.empty()
          ? l10n_util::GetStringUTF16(IDS_CHAT_UI_TITLE)
          : l10n_util::GetStringFUTF16(IDS_AI_CHAT_NOTIFICATION_TITLE,
                                       conversation_title);
  const std::u16string message = l10n_util::GetStringUTF16(GetMessageId(state));

  message_center::RichNotificationData data;

  auto notification = std::make_unique<message_center::Notification>(
      message_center::NOTIFICATION_TYPE_SIMPLE, notification_id, title, message,
      ui::ImageModel::FromImageSkia(gfx::CanvasImageSource::MakeImageSkia<
                                    AIChatNotificationIconSource>()),
      std::u16string(), GURL(),
      message_center::NotifierId(message_center::NotifierType::SYSTEM_COMPONENT,
                                 kAIChatNotifierId),
      data, nullptr);

  display_service->Display(NotificationHandler::Type::AI_CHAT, *notification,
                           nullptr);
}

void AIChatNotificationHelper::CloseCompletionNotification(
    const std::string& conversation_uuid) {
  auto* display_service =
      NotificationDisplayServiceFactory::GetForProfile(profile_);
  if (!display_service) {
    return;
  }
  display_service->Close(NotificationHandler::Type::AI_CHAT,
                         GetAIChatNotificationId(conversation_uuid));
}

}  // namespace ai_chat
