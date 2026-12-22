// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "messages/layouts/MessageLayout.hpp"

#include "Application.hpp"
#include "controllers/highlights/HighlightPhrase.hpp"
#include "messages/layouts/MessageLayoutContainer.hpp"
#include "messages/layouts/MessageLayoutContext.hpp"
#include "messages/layouts/MessageLayoutElement.hpp"
#include "messages/Message.hpp"
#include "messages/MessageElement.hpp"
#include "messages/Selection.hpp"
#include "providers/colors/ColorProvider.hpp"
#include "providers/moltorino/MoltorinoSupporterBadges.hpp"
#include "providers/ovtv/OvtvCosmetics.hpp"
#include "providers/seventv/SeventvBadges.hpp"
#include "providers/twitch/TwitchBadge.hpp"
#include "singletons/Settings.hpp"
#include "singletons/StreamerMode.hpp"
#include "singletons/ThemeCustomization.hpp"
#include "singletons/WindowManager.hpp"
#include "util/DebugCount.hpp"

#include <QApplication>
#include <QDebug>
#include <QPainter>
#include <QtGlobal>
#include <QThread>

#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

namespace chatterino {
namespace {

QString ovtvBadgeSlot(const MessageElement &element,
                      const QHash<const MessageElement *, QString> &generatedSlots)
{
    if (const auto it = generatedSlots.constFind(&element);
        it != generatedSlots.cend())
    {
        return it.value();
    }
    const auto flags = element.getFlags();
    if (flags.has(MessageElementFlag::BadgeSharedChannel))
    {
        return {};
    }
    if (const auto *badge = dynamic_cast<const BadgeElement *>(&element))
    {
        if (const auto setID = badge->twitchBadgeSetID())
        {
            return QStringLiteral("t:") + setID->trimmed().toLower();
        }
    }
    if (flags.has(MessageElementFlag::BadgeVanity))
    {
        return {};
    }
    if (flags.has(MessageElementFlag::BadgeChatterino))
    {
        return QStringLiteral("c");
    }
    if (flags.has(MessageElementFlag::BadgeFfz))
    {
        return QStringLiteral("ff");
    }
    if (flags.has(MessageElementFlag::BadgeFfzAp))
    {
        return QStringLiteral("fa");
    }
    if (flags.has(MessageElementFlag::BadgeBttv))
    {
        return QStringLiteral("bt");
    }
    if (flags.has(MessageElementFlag::BadgeMoltorino))
    {
        return QStringLiteral("m");
    }
    if (flags.has(MessageElementFlag::BadgeBluzyrino))
    {
        return QStringLiteral("bl");
    }
    if (flags.has(MessageElementFlag::BadgeJilChat))
    {
        return QStringLiteral("jc");
    }
    if (flags.has(MessageElementFlag::BadgeWydios))
    {
        return QStringLiteral("wy");
    }
    if (flags.has(MessageElementFlag::BadgeBadgeHQ))
    {
        return QStringLiteral("bh");
    }
    if (flags.has(MessageElementFlag::BadgeSevenTV))
    {
        return QStringLiteral("7");
    }
    if (flags.has(MessageElementFlag::BadgeHomiesSupporter))
    {
        return QStringLiteral("hs");
    }
    if (flags.has(MessageElementFlag::BadgeHomiesCustom))
    {
        return QStringLiteral("hc");
    }
    return {};
}

bool isTwitchBadgeElement(const MessageElement &element)
{
    return element.getFlags().hasAny(
        {MessageElementFlag::BadgeGlobalAuthority,
         MessageElementFlag::BadgeChannelAuthority,
         MessageElementFlag::BadgeSubscription, MessageElementFlag::BadgeVanity,
         MessageElementFlag::BadgePredictions,
         MessageElementFlag::BadgeSharedChannel});
}

}  // namespace


namespace {

uint32_t toCachedMessageMetric(size_t value)
{
    return static_cast<uint32_t>(std::min(
        value, static_cast<size_t>(std::numeric_limits<uint32_t>::max())));
}

struct ClientDetectionMarker {
    const QPixmap *icon = nullptr;
    QColor color;
    QString tooltip;
};

std::optional<ClientDetectionMarker> clientDetectionMarker(
    const Message &message, const MessagePreferences &preferences)
{
    static const QPixmap desktopIcon(
        QStringLiteral(":/badges/client-desktop.svg"));
    static const QPixmap androidIcon(
        QStringLiteral(":/badges/client-android.svg"));
    static const QPixmap iosIcon(QStringLiteral(":/badges/client-ios.svg"));
    static const QPixmap unknownIcon(
        QStringLiteral(":/badges/client-unknown.svg"));

    using Status = Message::ClientDetectionStatus;
    switch (message.clientDetection)
    {
        case Status::Web:
            return ClientDetectionMarker{
                &desktopIcon, preferences.clientDetectionWebColor,
                QStringLiteral("Sent from Twitch Web")};
        case Status::Android:
            return ClientDetectionMarker{
                &androidIcon, preferences.clientDetectionAndroidColor,
                QStringLiteral("Sent from Twitch for Android")};
        case Status::IOS:
            return ClientDetectionMarker{
                &iosIcon, preferences.clientDetectionIosColor,
                QStringLiteral("Sent from Twitch for iOS")};
        case Status::Abnormal:
            if (preferences.enableAbnormalClientDetectionHighlight)
            {
                return ClientDetectionMarker{
                    &unknownIcon, preferences.clientDetectionAbnormalColor,
                    QStringLiteral("Unrecognized message source")};
            }
            return std::nullopt;
        case Status::Unknown:
            return std::nullopt;
    }

    return std::nullopt;
}
}

MessageLayout::MessageLayout(MessagePtr message)
    : message_(std::move(message))
{
    DebugCount::increase(DebugObject::MessageLayout);
}

MessageLayout::~MessageLayout()
{
    this->deleteBuffer();
    DebugCount::decrease(DebugObject::MessageLayout);
}

const Message *MessageLayout::getMessage()
{
    return this->message_.get();
}

const MessagePtr &MessageLayout::getMessagePtr() const
{
    return this->message_;
}

int MessageLayout::getHeight() const
{
    return static_cast<int>(this->height_);
}

int MessageLayout::getFirstLineHeight() const
{
    return this->firstLineHeight_;
}

int MessageLayout::getWidth() const
{
    return this->width_;
}

size_t MessageLayout::getLineCount() const
{
    return this->lineCount_;
}

bool MessageLayout::layout(const MessageLayoutContext &ctx,
                           bool shouldInvalidateBuffer)
{
    return this->layoutImpl(ctx, shouldInvalidateBuffer, true);
}

bool MessageLayout::layoutForMeasurement(const MessageLayoutContext &ctx)
{
    return this->layoutImpl(ctx, false, false);
}

bool MessageLayout::layoutImpl(const MessageLayoutContext &ctx,
                               bool shouldInvalidateBuffer,
                               bool retainContainer)
{
    const bool hadContainer = this->container_ != nullptr;
    bool layoutRequired = retainContainer && !hadContainer;

    bool widthChanged = ctx.width != this->currentLayoutWidth_;
    layoutRequired |= widthChanged;
    this->currentLayoutWidth_ = ctx.width;

    const auto layoutGeneration = getApp()->getWindows()->getGeneration();
    if (this->layoutState_ != layoutGeneration)
    {
        layoutRequired = true;
        this->flags.set(MessageLayoutFlag::RequiresBufferUpdate);
        this->layoutState_ = layoutGeneration;
    }

    layoutRequired |= this->currentWordFlags_ != ctx.flags;
    this->currentWordFlags_ = ctx.flags;

    if (this->showHighlights_ != ctx.showHighlights())
    {
        this->showHighlights_ = ctx.showHighlights();
        this->flags.set(MessageLayoutFlag::RequiresBufferUpdate);
        layoutRequired = true;
    }

    if (this->autoModReviewExpanded_ != ctx.autoModReviewExpanded)
    {
        this->autoModReviewExpanded_ = ctx.autoModReviewExpanded;
        this->flags.set(MessageLayoutFlag::AutoModReviewSelected,
                        ctx.autoModReviewExpanded);
        this->flags.set(MessageLayoutFlag::RequiresBufferUpdate);
        layoutRequired = true;
    }

    if (this->flags.has(MessageLayoutFlag::AutoModReviewChannel) !=
        ctx.autoModReviewChannel)
    {
        this->flags.set(MessageLayoutFlag::AutoModReviewChannel,
                        ctx.autoModReviewChannel);
        this->flags.set(MessageLayoutFlag::RequiresBufferUpdate);
        layoutRequired = true;
    }

    layoutRequired |= this->flags.has(MessageLayoutFlag::RequiresLayout);
    this->flags.unset(MessageLayoutFlag::RequiresLayout);

    const int connectionMessageDelay =
        getSettings()->hideConnectionMessagesAfter;
    const bool hideConnectionMessage =
        this->connectionMessageExpired(connectionMessageDelay);
    this->connectionMessageHideDelay_ = connectionMessageDelay;
    if (this->connectionMessageHidden_ != hideConnectionMessage)
    {
        this->connectionMessageHidden_ = hideConnectionMessage;
        this->flags.set(MessageLayoutFlag::RequiresBufferUpdate);
        layoutRequired = true;
    }

    bool scaleChanged = this->scale_ != ctx.scale ||
                        this->imageScale_ != ctx.imageScale ||
                        this->emoteScale_ != ctx.emoteScale ||
                        this->badgeScale_ != ctx.badgeScale ||
                        this->centerBadges_ != ctx.centerBadges;
    layoutRequired |= scaleChanged;
    this->scale_ = ctx.scale;
    this->imageScale_ = ctx.imageScale;
    this->emoteScale_ = ctx.emoteScale;
    this->badgeScale_ = ctx.badgeScale;
    this->centerBadges_ = ctx.centerBadges;

    if (!layoutRequired)
    {
        if (shouldInvalidateBuffer)
        {
            this->invalidateBuffer();
            return true;
        }
        return false;
    }

    qreal oldHeight = this->height_;
    this->actuallyLayout(ctx);
    if (widthChanged || this->height_ != oldHeight)
    {
        this->deleteBuffer();
    }
    this->invalidateBuffer();

    if (!retainContainer && !hadContainer)
    {
        this->container_.reset();
    }

    return true;
}

void MessageLayout::actuallyLayout(const MessageLayoutContext &ctx)
{
    ctx.resetMessageTextCursor();
#ifdef FOURTF
    this->layoutCount_++;
#endif

    if (!this->container_)
    {
        this->container_ = std::make_unique<MessageLayoutContainer>();
    }
    auto &container = *this->container_;

    auto messageFlags = this->message_->flags;

    if (this->flags.has(MessageLayoutFlag::Expanded) ||
        (ctx.flags.has(MessageElementFlag::ModeratorTools) &&
         !this->message_->flags.has(MessageFlag::Disabled)))
    {
        messageFlags.unset(MessageFlag::Collapsed);
    }

    bool hideModerated = getSettings()->hideModerated;
    bool hideModerationActions = getSettings()->hideModerationActions;
    bool hideBlockedTermAutomodMessages =
        getSettings()->showBlockedTermAutomodMessages.getEnum() ==
        ShowModerationState::Never;
    bool hideSimilar = getSettings()->hideSimilar;
    bool hideReplies = !ctx.flags.has(MessageElementFlag::RepliedMessage);
    const bool hideGigantifyReward =
        this->message_->usesTwitchGigantifyPresentation();
    const bool hideClientNonce = this->message_->isHiddenByClientNonce();

    container.beginLayout(ctx.width, this->scale_, this->imageScale_,
                          this->emoteScale_, this->badgeScale_,
                          this->centerBadges_, messageFlags);
    this->ovtvBadges_.clear();

    std::vector<MessageElement *> displayElements;
    displayElements.reserve(this->message_->elements.size() + 4);
    QHash<const MessageElement *, QString> generatedSlots;

    const bool twitchMessage =
        this->message_->platform == MessagePlatform::AnyOrTwitch;
    const bool hasSenderName = std::ranges::any_of(
        this->message_->elements, [](const auto &element) {
            return element->getFlags().has(MessageElementFlag::OvtvDisplayName) &&
                   element->getFlags().has(MessageElementFlag::Username);
        });
    const auto profile =
        twitchMessage && hasSenderName && !this->message_->loginName.isEmpty()
            ? OvtvCosmetics::instance()->findLogin(this->message_->loginName,
                                                   this->message_->userID)
            : std::nullopt;

    std::optional<MoltorinoVanityLayout> vanityLayout;
    if (getSettings()->useCustomBadgeLayouts &&
        !this->message_->userID.isEmpty())
    {
        if (auto *provider = getApp()->getMoltorinoSupporterBadges())
        {
            vanityLayout = provider->getVanityLayout(this->message_->userID);
        }
    }
    const auto slotVisible = [&vanityLayout](const QString &slot) {
        return !vanityLayout ||
               vanity::detail::isBadgeVisible(*vanityLayout, slot);
    };

    std::vector<std::pair<MessageElement *, QString>> vanityBadges;
    MessageElement *sevenTvBadge = nullptr;
    if (profile)
    {
        const std::array<std::pair<QString, QString>, 3> vanityIds{{
            {profile->twitch, QStringLiteral("tv")},
            {profile->ffz, QStringLiteral("ff")},
            {profile->chatterino, QStringLiteral("c")},
        }};
        for (const auto &[id, slot] : vanityIds)
        {
            if (id.isEmpty())
            {
                continue;
            }
            if (auto badge = ovtvBadge(id))
            {
                auto element = std::make_unique<BadgeElement>(
                    badge, MessageElementFlag::BadgeVanity);
                element->setTooltip(QStringLiteral("OVTV cosmetic: ") +
                                    badge->tooltip.string);
                // Stored OVTV vanity badges have no layout slot, matching
                // the ordering used when a message is first built.
                generatedSlots.insert(element.get(), QString{});
                (void)slot;
                vanityBadges.emplace_back(element.get(), slot);
                this->ovtvBadges_.push_back(std::move(element));
            }
            else if (id.size() == 26 && !id.contains(u':'))
            {
                getApp()->getSeventvBadges()->loadBadgeByID(id);
            }
        }
        if (!profile->badge.isEmpty() && slotVisible(QStringLiteral("7")))
        {
            if (auto badge = ovtvBadge(profile->badge))
            {
                auto element = std::make_unique<BadgeElement>(
                    badge, MessageElementFlag::BadgeSevenTV);
                generatedSlots.insert(element.get(), QStringLiteral("7"));
                sevenTvBadge = element.get();
                this->ovtvBadges_.push_back(std::move(element));
            }
            else
            {
                getApp()->getSeventvBadges()->loadBadgeByID(profile->badge);
            }
        }
    }

    size_t vanityInsert = std::numeric_limits<size_t>::max();
    size_t sevenTvInsert = std::numeric_limits<size_t>::max();
    bool passedTwitchBadges = false;
    for (const auto &element : this->message_->elements)
    {
        const auto flags = element->getFlags();
        if (flags.has(MessageElementFlag::OvtvAppliedCosmetic))
        {
            continue;
        }
        if (profile && flags.has(MessageElementFlag::OvtvNativeCosmetic))
        {
            if (flags.has(MessageElementFlag::BadgeSevenTV) &&
                sevenTvInsert == std::numeric_limits<size_t>::max())
            {
                sevenTvInsert = displayElements.size();
            }
            if (vanityInsert == std::numeric_limits<size_t>::max() &&
                !flags.has(MessageElementFlag::BadgeSevenTV) &&
                !isTwitchBadgeElement(*element))
            {
                vanityInsert = displayElements.size();
            }
            if (isTwitchBadgeElement(*element))
            {
                passedTwitchBadges = true;
            }
            continue;
        }

        if (isTwitchBadgeElement(*element) &&
            !flags.has(MessageElementFlag::OvtvAppliedCosmetic))
        {
            passedTwitchBadges = true;
        }
        else if (vanityInsert == std::numeric_limits<size_t>::max() &&
                 ((passedTwitchBadges &&
                   flags.hasAny(MessageElementFlag::Badges)) ||
                  (!passedTwitchBadges &&
                   flags.hasAny(MessageElementFlag::Badges) &&
                   !isTwitchBadgeElement(*element)) ||
                  flags.has(MessageElementFlag::Pronouns) ||
                  flags.has(MessageElementFlag::Username)))
        {
            vanityInsert = displayElements.size();
        }
        if (sevenTvInsert == std::numeric_limits<size_t>::max() &&
            (flags.hasAny({MessageElementFlag::BadgeHomiesSupporter,
                           MessageElementFlag::BadgeHomiesCustom,
                           MessageElementFlag::Pronouns}) ||
             flags.has(MessageElementFlag::Username)))
        {
            sevenTvInsert = displayElements.size();
        }
        displayElements.push_back(element.get());
    }
    if (vanityInsert == std::numeric_limits<size_t>::max())
    {
        vanityInsert = displayElements.size();
    }
    if (sevenTvInsert == std::numeric_limits<size_t>::max())
    {
        sevenTvInsert = displayElements.size();
    }

    if (sevenTvBadge != nullptr)
    {
        displayElements.insert(displayElements.begin() +
                                   static_cast<ptrdiff_t>(sevenTvInsert),
                               sevenTvBadge);
        if (vanityInsert > sevenTvInsert)
        {
            ++vanityInsert;
        }
    }
    if (!vanityBadges.empty())
    {
        std::vector<MessageElement *> inserted;
        inserted.reserve(vanityBadges.size());
        for (const auto &[element, slot] : vanityBadges)
        {
            inserted.push_back(element);
        }
        displayElements.insert(
            displayElements.begin() + static_cast<ptrdiff_t>(vanityInsert),
            inserted.begin(), inserted.end());
    }

    if (vanityLayout && profile)
    {
        size_t firstBadge = displayElements.size();
        size_t badgeEnd = 0;
        for (size_t i = 0; i < displayElements.size(); ++i)
        {
            const auto flags = displayElements[i]->getFlags();
            if (flags.hasAny(MessageElementFlag::Badges))
            {
                firstBadge = std::min(firstBadge, i);
                badgeEnd = i + 1;
            }
            else if (firstBadge != displayElements.size() &&
                     (flags.has(MessageElementFlag::Pronouns) ||
                      flags.has(MessageElementFlag::Username)))
            {
                break;
            }
        }
        if (firstBadge < badgeEnd)
        {
            auto layout = *vanityLayout;
            std::vector<QString> activeSlots;
            for (size_t i = firstBadge; i < badgeEnd; ++i)
            {
                const auto slot = vanity::detail::badgeOrderSlot(
                    ovtvBadgeSlot(*displayElements[i], generatedSlots));
                if (!slot.isEmpty())
                {
                    activeSlots.push_back(slot);
                }
            }
            vanity::detail::appendMissingBadgeKeys(layout, activeSlots);

            QHash<QString, int> requestedRanks;
            for (int index = 0; index < static_cast<int>(layout.order.size());
                 ++index)
            {
                requestedRanks.insert(layout.order.at(index), index);
            }
            const auto customRankCount = requestedRanks.size();
            const auto defaultRank = [](const QString &slot) {
                static constexpr std::array<QStringView, 16> order{
                    u"ta", u"ts", u"tv", u"tp", u"c",  u"ff", u"fa", u"bt",
                    u"bl", u"jc", u"wy", u"bh", u"m",  u"7",  u"hc", u"hs",
                };
                return static_cast<int>(
                    std::ranges::find(order, slot) - order.begin());
            };
            std::stable_sort(
                displayElements.begin() + static_cast<ptrdiff_t>(firstBadge),
                displayElements.begin() + static_cast<ptrdiff_t>(badgeEnd),
                [&](const MessageElement *left, const MessageElement *right) {
                    const auto leftSlot = vanity::detail::badgeOrderSlot(
                        ovtvBadgeSlot(*left, generatedSlots));
                    const auto rightSlot = vanity::detail::badgeOrderSlot(
                        ovtvBadgeSlot(*right, generatedSlots));
                    if (leftSlot.isEmpty() || rightSlot.isEmpty())
                    {
                        return leftSlot.isEmpty() && !rightSlot.isEmpty();
                    }
                    const int leftRank = requestedRanks.value(
                        leftSlot, customRankCount + defaultRank(leftSlot));
                    const int rightRank = requestedRanks.value(
                        rightSlot, customRankCount + defaultRank(rightSlot));
                    return leftRank < rightRank;
                });
        }
    }

    std::optional<ClientDetectionMarker> clientMarker;
    if (ctx.preferences != nullptr &&
        ctx.preferences->enableClientDetectionIcon &&
        ctx.flags.has(MessageElementFlag::Username))
    {
        clientMarker = clientDetectionMarker(*this->message_, *ctx.preferences);
    }
    bool clientMarkerAdded = false;

    for (auto *element : displayElements)
    {
        if (hideClientNonce)
        {
            break;
        }
        if (element->getFlags().has(
                MessageElementFlag::AutoModReviewExpanded) &&
            !ctx.autoModReviewExpanded)
        {
            continue;
        }
        if (element->getFlags().has(MessageElementFlag::AutoModReviewCompact) &&
            ctx.autoModReviewExpanded)
        {
            continue;
        }
        if (hideGigantifyReward &&
            element->getFlags().hasAny(
                {MessageElementFlag::ChannelPointReward,
                 MessageElementFlag::ChannelPointRewardHeader}))
        {
            continue;
        }

        if (hideModerated && this->message_->flags.has(MessageFlag::Disabled))
        {
            continue;
        }

        if (this->connectionMessageHidden_)
        {
            continue;
        }

        if (hideBlockedTermAutomodMessages &&
            this->message_->flags.has(MessageFlag::AutoModBlockedTerm))
        {

            continue;
        }

        if (this->message_->flags.has(MessageFlag::RestrictedMessage))
        {
            if (getApp()->getStreamerMode()->shouldHideRestrictedUsers())
            {

                continue;
            }
        }

        if (this->message_->flags.has(MessageFlag::ModerationAction))
        {
            if (hideModerationActions ||
                getApp()->getStreamerMode()->shouldHideModActions())
            {

                continue;
            }
        }

        if (hideSimilar && this->message_->flags.has(MessageFlag::Similar))
        {
            continue;
        }

        if (hideReplies &&
            element->getFlags().has(MessageElementFlag::RepliedMessage))
        {
            continue;
        }

        if (!clientMarkerAdded && clientMarker &&
            (element->getFlags().hasAny(
                 {MessageElementFlag::Badges, MessageElementFlag::Pronouns}) ||
             element->getFlags().has(MessageElementFlag::Username)))
        {
            container.addElement(new ClientDetectionLayoutElement(
                *clientMarker->icon, clientMarker->color, clientMarker->tooltip,
                container.getBadgeScale()));
            clientMarkerAdded = true;
        }

        element->addToContainer(container, ctx);
    }

    if (this->height_ != container.getHeight())
    {
        this->deleteBuffer();
    }

    container.endLayout();
    this->height_ = container.getHeight();
    this->firstLineHeight_ = container.getFirstLineHeight();
    this->width_ = static_cast<int>(container.getWidth());
    this->lineCount_ = toCachedMessageMetric(container.getLineCount());
    this->firstMessageCharacterIndex_ =
        toCachedMessageMetric(container.getFirstMessageCharacterIndex());
    this->lastCharacterIndex_ =
        toCachedMessageMetric(container.getLastCharacterIndex());

    this->flags.unset(MessageLayoutFlag::Collapsed);
    if (container.isCollapsed())
    {
        this->flags.set(MessageLayoutFlag::Collapsed);
    }
}

bool MessageLayout::connectionMessageExpired(int delay) const
{
    if (delay < 0 || !this->message_->isConnectionMessage())
    {
        return false;
    }

    // Stay hidden: the age wraps every 24 hours, so an old message would
    // otherwise show up again a day later
    if (this->connectionMessageHidden_ &&
        this->connectionMessageHideDelay_ == delay)
    {
        return true;
    }

    return this->message_->msecsSinceParsed() >= delay * 1000LL;
}

MessagePaintResult MessageLayout::paint(const MessagePaintContext &ctx)
{
    MessagePaintResult result;
    if (!this->container_)
    {
        return result;
    }
    auto &container = *this->container_;

    QPixmap *pixmap = this->ensureBuffer(ctx.painter, ctx.canvasWidth,
                                         ctx.messageColors.hasTransparency);

    if (!this->bufferValid_)
    {
        if (ctx.messageColors.hasTransparency)
        {
            pixmap->fill(Qt::transparent);
        }
        this->updateBuffer(pixmap, ctx);
    }

    ctx.painter.drawPixmap(QPoint{0, ctx.y}, *pixmap);

    const AnimatedMessageShadow animatedShadow{
        ctx.messageShadowColor,
        ctx.messageShadowOpacity / 100.0,
        QPointF(ctx.messageShadowOffset) * this->scale_,
        std::clamp(ctx.messageShadowBlur, 0, 8) * this->scale_,
        ctx.messageShadowEmotes,
    };
    const auto *shadow = ctx.paintMessageShadow && ctx.messageShadowOpacity > 0
                             ? &animatedShadow
                             : nullptr;
    const auto animatedRegions = container.paintAnimatedElements(
        ctx.painter, ctx.y, ctx.isCollapsed, shadow, ctx.hoveredElement,
        ctx.hoverAnimateOnly);
    result.animatedRegion += animatedRegions.periodic;
    result.selfTimedAnimatedRegion += animatedRegions.selfTimed;

    if (this->message_->flags.has(MessageFlag::Disabled))
    {
        ctx.painter.fillRect(
            QRect{
                0,
                ctx.y,
                pixmap->width(),
                pixmap->height(),
            },
            ctx.messageColors.disabled);
    }

    if (this->message_->flags.has(MessageFlag::RecentMessage) &&
        ctx.preferences.fadeMessageHistory)
    {
        ctx.painter.fillRect(
            QRect{
                0,
                ctx.y,
                pixmap->width(),
                pixmap->height(),
            },
            ctx.messageColors.disabled);
    }

    if (ctx.preferences.showHighlights && !ctx.isMentions &&
        ((this->message_->flags.has(MessageFlag::RedeemedChannelPointReward) &&
          !this->message_->usesTwitchGigantifyPresentation()) ||
         this->message_->flags.has(MessageFlag::RedeemedHighlight)) &&
        ctx.preferences.enableRedeemedHighlight)
    {
        ctx.painter.fillRect(
            QRect{
                0,
                ctx.y,
                static_cast<int>(this->scale_ * 4),
                pixmap->height(),
            },
            *ColorProvider::instance().color(ColorType::RedeemedHighlight));
    }

    if (!ctx.selection.isEmpty())
    {
        container.paintSelection(ctx.painter, ctx.messageIndex,
                                 ctx.selection, ctx.y);
    }

    if (ctx.preferences.separateMessages)
    {
        ctx.painter.fillRect(
            QRectF{
                0.0,
                static_cast<qreal>(ctx.y),
                static_cast<qreal>(ctx.canvasWidth),
                1.0,
            },
            ctx.messageColors.messageSeperator);
    }

    if (ctx.isLastReadMessage)
    {
        QColor color;
        if (ctx.preferences.lastMessageColor.isValid())
        {
            color = ctx.preferences.lastMessageColor;
        }
        else
        {
            color = ctx.isWindowFocused
                        ? ctx.messageColors.focusedLastMessageLine
                        : ctx.messageColors.unfocusedLastMessageLine;
        }

        QBrush brush(color, ctx.preferences.lastMessagePattern);

        ctx.painter.fillRect(
            QRectF{
                0,
                ctx.y + container.getHeight() - 1,
                static_cast<qreal>(pixmap->width()),
                1,
            },
            brush);
    }

    this->bufferValid_ = true;

    return result;
}

QPixmap *MessageLayout::ensureBuffer(QPainter &painter, qreal width, bool clear)
{
    if (this->buffer_ != nullptr)
    {
        return this->buffer_.get();
    }

    this->buffer_ = std::make_unique<QPixmap>(
        static_cast<int>(width * painter.device()->devicePixelRatioF()),
        static_cast<int>(this->height_ *
                         painter.device()->devicePixelRatioF()));
    this->buffer_->setDevicePixelRatio(painter.device()->devicePixelRatioF());

    if (clear)
    {
        this->buffer_->fill(Qt::transparent);
    }

    this->bufferValid_ = false;
    DebugCount::increase(DebugObject::MessageDrawingBuffer);
    return this->buffer_.get();
}

void MessageLayout::updateBuffer(QPixmap *buffer,
                                 const MessagePaintContext &ctx)
{
    if (buffer->isNull() || !this->container_)
    {
        return;
    }

    QPainter painter(buffer);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    QColor backgroundColor = [&] {
        if (ctx.preferences.alternateMessages &&
            this->flags.has(MessageLayoutFlag::AlternateBackground))
        {
            return ctx.messageColors.alternateBg;
        }

        return ctx.messageColors.regularBg;
    }();

    if (ctx.preferences.showHighlights &&
        this->flags.has(MessageLayoutFlag::AutoModReviewSelected))
    {
        auto selection = ctx.messageColors.selection;
        selection.setAlpha(26);
        backgroundColor = blendThemeHighlight(backgroundColor, selection, 0);
    }

    if (ctx.preferences.showHighlights)
    {
        if (this->message_->flags.has(MessageFlag::FirstMessage) &&
            ctx.preferences.enableFirstMessageHighlight)
        {
            backgroundColor = blendThemeHighlight(
                backgroundColor,
                *ctx.colorProvider.color(ColorType::FirstMessageHighlight),
                ctx.highlightOpacityAdjustment);
        }
        else if (this->message_->flags.has(MessageFlag::WatchStreak) &&
                 ctx.preferences.enableWatchStreakHighlight)
        {
            backgroundColor = blendThemeHighlight(
                backgroundColor,
                *ctx.colorProvider.color(ColorType::WatchStreak),
                ctx.highlightOpacityAdjustment);
        }
        else if ((this->message_->flags.has(MessageFlag::Highlighted) ||
                  this->message_->flags.has(MessageFlag::HighlightedWhisper)) &&
                 !this->flags.has(MessageLayoutFlag::IgnoreHighlights))
        {
            assert(this->message_->highlightColor);
            if (this->message_->highlightColor)
            {
                backgroundColor = blendThemeHighlight(
                    backgroundColor, *this->message_->highlightColor,
                    ctx.highlightOpacityAdjustment);
            }
        }
        else if (this->message_->flags.has(MessageFlag::Announcement) &&
                 ctx.preferences.enableAnnouncementHighlight)
        {
            backgroundColor = blendThemeHighlight(
                backgroundColor,
                *ctx.colorProvider.color(colorTypeFromHelixAnnouncementColor(
                    this->message_->announcementColor,
                    ctx.preferences.enableColoredAnnouncementHighlight)),
                ctx.highlightOpacityAdjustment);
        }
        else if (this->message_->flags.has(MessageFlag::Subscription) &&
                 ctx.preferences.enableSubHighlight)
        {
            backgroundColor = blendThemeHighlight(
                backgroundColor,
                *ctx.colorProvider.color(ColorType::Subscription),
                ctx.highlightOpacityAdjustment);
        }
        else if ((this->message_->flags.has(MessageFlag::RedeemedHighlight) ||
                  (this->message_->flags.has(
                       MessageFlag::RedeemedChannelPointReward) &&
                   !this->message_->usesTwitchGigantifyPresentation())) &&
                 ctx.preferences.enableRedeemedHighlight)
        {
            backgroundColor = blendThemeHighlight(
                backgroundColor,
                *ctx.colorProvider.color(ColorType::RedeemedHighlight),
                ctx.highlightOpacityAdjustment);
        }
        else if (this->message_->flags.has(MessageFlag::ChatWarning) &&
                 ctx.preferences.enableAutomodHighlight)
        {
            backgroundColor = blendThemeHighlight(
                backgroundColor,
                *ctx.colorProvider.color(ColorType::AutomodHighlight),
                ctx.highlightOpacityAdjustment);
        }
        else if (this->message_->flags.has(MessageFlag::AutoMod) ||
                 this->message_->flags.has(MessageFlag::LowTrustUsers))
        {
            if (this->message_->autoModReview)
            {
                if (ctx.preferences.enableAutomodHighlight)
                {
                    auto accent =
                        *ctx.colorProvider.color(ColorType::AutomodHighlight);
                    if (this->flags.has(
                            MessageLayoutFlag::AutoModReviewChannel))
                    {
                        accent.setAlpha(18);
                    }
                    backgroundColor =
                        blendThemeHighlight(backgroundColor, accent,
                                            ctx.highlightOpacityAdjustment);
                }
            }
            else if (ctx.preferences.enableAutomodHighlight &&
                     (this->message_->flags.has(
                          MessageFlag::AutoModOffendingMessage) ||
                      this->message_->flags.has(
                          MessageFlag::AutoModOffendingMessageHeader)))
            {
                backgroundColor = blendThemeHighlight(
                    backgroundColor,
                    *ctx.colorProvider.color(ColorType::AutomodHighlight),
                    ctx.highlightOpacityAdjustment);
            }
            else if (ctx.preferences.enableAutomodHighlight)
            {
                backgroundColor = blendThemeHighlight(
                    backgroundColor,
                    HighlightPhrase::FALLBACK_AUTOMOD_HIGHLIGHT_COLOR,
                    ctx.highlightOpacityAdjustment);
            }
        }
        else if (this->message_->flags.has(MessageFlag::Debug))
        {
            backgroundColor = QColor("#4A273D");
        }
        else if ((ctx.preferences.enableClientDetectionHighlight &&
                  this->message_->clientDetection !=
                      Message::ClientDetectionStatus::Unknown &&
                  this->message_->clientDetection !=
                      Message::ClientDetectionStatus::Abnormal) ||
                 (ctx.preferences.enableAbnormalClientDetectionHighlight &&
                  this->message_->clientDetection ==
                      Message::ClientDetectionStatus::Abnormal))
        {
            switch (this->message_->clientDetection)
            {
                case Message::ClientDetectionStatus::Web:
                    backgroundColor = blendThemeHighlight(
                        backgroundColor,
                        ctx.preferences.clientDetectionWebColor,
                        ctx.highlightOpacityAdjustment);
                    break;
                case Message::ClientDetectionStatus::Android:
                    backgroundColor = blendThemeHighlight(
                        backgroundColor,
                        ctx.preferences.clientDetectionAndroidColor,
                        ctx.highlightOpacityAdjustment);
                    break;
                case Message::ClientDetectionStatus::IOS:
                    backgroundColor = blendThemeHighlight(
                        backgroundColor,
                        ctx.preferences.clientDetectionIosColor,
                        ctx.highlightOpacityAdjustment);
                    break;
                case Message::ClientDetectionStatus::Abnormal:
                    backgroundColor = blendThemeHighlight(
                        backgroundColor,
                        ctx.preferences.clientDetectionAbnormalColor,
                        ctx.highlightOpacityAdjustment);
                    break;
                case Message::ClientDetectionStatus::Unknown:
                    break;
            }
        }
        else if (this->message_->flags.has(
                     MessageFlag::UncategorizedNotification))
        {
            backgroundColor = blendThemeHighlight(
                backgroundColor,
                *ctx.colorProvider.color(ColorType::Subscription),
                ctx.highlightOpacityAdjustment);
        }
    }

    painter.fillRect(buffer->rect(), backgroundColor);
    if (ctx.preferences.showHighlights && this->message_->autoModReview)
    {
        const bool selected =
            this->flags.has(MessageLayoutFlag::AutoModReviewSelected);
        auto accent =
            selected ? ctx.messageColors.linkText
                     : *ctx.colorProvider.color(ColorType::AutomodHighlight);
        accent.setAlpha(selected ? 205 : 110);
        painter.fillRect(
            QRectF(0, 0, std::max(1.0, (selected ? 2.0 : 1.0) * this->scale_),
                   buffer->height()),
            accent);
    }

    if (ctx.paintMessageShadow && ctx.messageShadowOpacity > 0)
    {
        QImage shadow(buffer->size(), QImage::Format_ARGB32_Premultiplied);
        shadow.setDevicePixelRatio(buffer->devicePixelRatio());
        shadow.fill(Qt::transparent);
        {
            QPainter shadowPainter(&shadow);
            shadowPainter.setRenderHint(QPainter::SmoothPixmapTransform);

            this->container_->paintElements(shadowPainter, ctx, false,
                                            ctx.messageShadowEmotes);
            shadowPainter.setCompositionMode(
                QPainter::CompositionMode_SourceIn);
            shadowPainter.fillRect(
                QRectF(QPointF(), shadow.deviceIndependentSize()),
                ctx.messageShadowColor);
        }
        const int blur = std::clamp(ctx.messageShadowBlur, 0, 8);
        if (blur > 0)
        {
            const auto pixelRadius =
                qRound(blur * this->scale_ * shadow.devicePixelRatio());
            shadow = blurThemeShadow(std::move(shadow), pixelRadius);
        }
        const auto shadowPixmap = QPixmap::fromImage(std::move(shadow));

        painter.save();
        const QPointF offset{
            ctx.messageShadowOffset.x() * this->scale_,
            ctx.messageShadowOffset.y() * this->scale_,
        };
        painter.setOpacity(ctx.messageShadowOpacity / 100.0);
        painter.drawPixmap(offset, shadowPixmap);
        painter.restore();
    }

    assert(this->container_);
    this->container_->paintElements(painter, ctx);

#ifdef FOURTF
    painter.setPen(QColor(255, 0, 0));
    painter.drawRect(buffer->rect().x(), buffer->rect().y(),
                     buffer->rect().width() - 1, buffer->rect().height() - 1);

    QTextOption option;
    option.setAlignment(Qt::AlignRight | Qt::AlignTop);

    painter.drawText(QRectF(1, 1, this->container_->getWidth() - 3, 1000),
                     QString::number(this->layoutCount_) + ", " +
                         QString::number(++this->bufferUpdatedCount_),
                     option);
#endif
}

void MessageLayout::invalidateBuffer()
{
    this->bufferValid_ = false;
}

void MessageLayout::deleteBuffer()
{
    if (this->buffer_ != nullptr)
    {
        DebugCount::decrease(DebugObject::MessageDrawingBuffer);

        this->buffer_ = nullptr;
    }
}

void MessageLayout::deleteCache()
{
    if (this->container_)
    {
        this->container_->releasePickerImages();
    }
    this->deleteBuffer();
    this->container_.reset();
}

bool MessageLayout::hasCache() const
{
    return this->container_ != nullptr;
}

const MessageLayoutElement *MessageLayout::getElementAt(QPointF point) const
{

    return this->container_ ? this->container_->getElementAt(point) : nullptr;
}

std::pair<int, int> MessageLayout::getWordBounds(
    const MessageLayoutElement *hoveredElement, QPointF relativePos) const
{

    if (hoveredElement->getWordId() != -1)
    {
        assert(this->container_);
        return this->container_->getWordBounds(hoveredElement);
    }

    const auto wordStart = this->getSelectionIndex(relativePos) -
                           hoveredElement->getMouseOverIndex(relativePos);
    const auto selectionLength = hoveredElement->getSelectionIndexCount();
    const auto length = hoveredElement->hasTrailingSpace() ? selectionLength - 1
                                                           : selectionLength;

    return {wordStart, wordStart + length};
}

size_t MessageLayout::getLastCharacterIndex() const
{
    return this->lastCharacterIndex_;
}

size_t MessageLayout::getFirstMessageCharacterIndex() const
{
    return this->firstMessageCharacterIndex_;
}

size_t MessageLayout::getSelectionIndex(QPointF position) const
{
    return this->container_ ? this->container_->getSelectionIndex(position) : 0;
}

void MessageLayout::addSelectionText(QString &str, uint32_t from, uint32_t to,
                                     CopyMode copymode)
{
    if (this->container_)
    {
        this->container_->addSelectionText(str, from, to, copymode);
    }
}

}
