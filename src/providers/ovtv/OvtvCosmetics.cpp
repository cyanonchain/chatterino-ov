#include "providers/ovtv/OvtvCosmetics.hpp"

#include "Application.hpp"
#include "common/network/NetworkRequest.hpp"
#include "common/network/NetworkResult.hpp"
#include "providers/chatterino/ChatterinoBadges.hpp"
#include "providers/ffz/FfzBadges.hpp"
#include "providers/seventv/SeventvBadges.hpp"
#include "providers/seventv/SeventvPaints.hpp"
#include "providers/twitch/TwitchBadges.hpp"
#include "singletons/WindowManager.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <mutex>

namespace chatterino {
namespace {

QString text(const QJsonValue &value, int limit)
{
    const auto s = value.toString();
    return s.size() <= limit ? s : QString{};
}

}  // namespace

OvtvProfile OvtvProfile::parse(const QJsonObject &object)
{
    OvtvProfile profile;
    profile.uid = text(object["uid"], 32);
    profile.login = text(object["login"], 25).toLower();
    profile.displayName = text(object["displayName"], 64).trimmed();
    static const QRegularExpression unsafe(
        QStringLiteral("[\\p{Cc}\\x{061c}\\x{200e}\\x{200f}\\x{2028}-\\x{202e}"
                       "\\x{2066}-\\x{2069}]"));
    if (unsafe.match(profile.displayName).hasMatch())
    {
        profile.displayName.clear();
    }
    profile.paint = text(object["paints"], 256);
    profile.badge = text(object["badges"], 256);
    profile.twitch = text(object["twitch"], 256);
    profile.ffz = text(object["ffz"], 256);
    profile.chatterino = text(object["chatterino"], 256);
    return profile;
}

QJsonObject OvtvProfile::cosmetics() const
{
    const auto slot = [](const QString &id) {
        return id.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(id);
    };
    return {{"displayName", displayName}, {"paints", slot(paint)},
            {"badges", slot(badge)},      {"twitch", slot(twitch)},
            {"ffz", slot(ffz)},           {"chatterino", slot(chatterino)}};
}

EmotePtr ovtvBadge(const QString &id)
{
    if (id.isEmpty())
    {
        return {};
    }
    auto *app = getApp();
    if (id.startsWith("twitch:"))
    {
        const auto key = id.mid(7);
        return app->getTwitchBadges()
            ->badge(key.section('/', 0, 0), key.section('/', 1, 1))
            .value_or(nullptr);
    }
    if (id.startsWith("chatterino:"))
    {
        return app->getChatterinoBadges()->getBadgeByName(id);
    }
    if (id.startsWith("ffz:"))
    {
        const auto badge = app->getFfzBadges()->getBadge(id.mid(4).toInt());
        return badge ? badge->emote : nullptr;
    }
    return app->getSeventvBadges()->getBadgeByID(id).value_or(nullptr);
}

OvtvCosmetics *OvtvCosmetics::instance()
{
    static auto *provider = new OvtvCosmetics;
    return provider;
}

OvtvCosmetics::OvtvCosmetics()
{
    // Conditional requests return 304 when the public profile list is unchanged,
    // so checking every 30 seconds stays small.
    this->timer_.setInterval(30 * 1000);
    QObject::connect(&this->timer_, &QTimer::timeout, this, [this] {
        this->refresh();
    });

    this->badgeRetry_.setInterval(2000);
    QObject::connect(&this->badgeRetry_, &QTimer::timeout, this, [this] {
        this->refreshLoadedBadges();
    });
}

void OvtvCosmetics::start()
{
    if (this->timer_.isActive())
    {
        return;
    }
    this->refresh();
    this->timer_.start();
}

std::optional<OvtvProfile> OvtvCosmetics::findLogin(const QString &login,
                                                    const QString &uid) const
{
    std::shared_lock lock(this->mutex_);
    const auto it = this->byLogin_.constFind(login.toLower());
    if (it == this->byLogin_.cend() || (!uid.isEmpty() && uid != it->uid))
    {
        return std::nullopt;
    }
    return it.value();
}

void OvtvCosmetics::preload(const OvtvProfile &profile)
{
    auto *app = tryGetApp();
    if (!app)
    {
        return;
    }
    if (!profile.paint.isEmpty())
    {
        app->getSeventvPaints()->loadPaintByID(profile.paint);
    }
    if (!profile.badge.isEmpty())
    {
        app->getSeventvBadges()->loadBadgeByID(profile.badge);
    }
}

void OvtvCosmetics::apply(const QByteArray &body, const QString &etag)
{
    const auto rows = QJsonDocument::fromJson(body).object().value("profiles");
    if (!rows.isArray())
    {
        return;
    }
    QHash<QString, OvtvProfile> next;
    for (const auto &row : rows.toArray())
    {
        const auto profile = OvtvProfile::parse(row.toObject());
        if (profile.login.isEmpty() || profile.uid.isEmpty())
        {
            return;
        }
        next.insert(profile.login, profile);
    }
    this->etag_ = etag;
    {
        std::unique_lock lock(this->mutex_);
        if (next == this->byLogin_)
        {
            return;
        }
        this->byLogin_ = next;
    }
    if (this->timer_.isActive())
    {
        for (const auto &profile : std::as_const(next))
        {
            this->preload(profile);
        }
        if (auto *app = tryGetApp())
        {
            if (auto *windows = app->getWindows())
            {
                // Rebuild message layouts so names and badges already in chat
                // follow the updated profiles, including paint changes.
                windows->forceLayoutChannelViews();
            }
        }
        this->badgeRetryAttempts_ = 0;
        this->badgeRetry_.start();
    }
    Q_EMIT this->changed();
}

void OvtvCosmetics::refreshLoadedBadges()
{
    bool pending = false;
    {
        std::shared_lock lock(this->mutex_);
        for (const auto &profile : std::as_const(this->byLogin_))
        {
            for (const auto &id : {profile.badge, profile.twitch, profile.ffz,
                                   profile.chatterino})
            {
                if (!id.isEmpty() && !ovtvBadge(id))
                {
                    pending = true;
                    if (!id.contains(u':'))
                    {
                        if (auto *app = tryGetApp())
                        {
                            app->getSeventvBadges()->loadBadgeByID(id);
                        }
                    }
                }
            }
        }
    }
    ++this->badgeRetryAttempts_;
    if (auto *app = tryGetApp())
    {
        if (auto *windows = app->getWindows())
        {
            windows->forceLayoutChannelViews();
        }
    }
    // Badge definitions can arrive after the profile list. Stop once they are
    // available, or after a limited number of checks.
    if (!pending || this->badgeRetryAttempts_ >= 15)
    {
        this->badgeRetry_.stop();
    }
}

void OvtvCosmetics::refresh()
{
    const auto generation = ++this->generation_;
    auto request = NetworkRequest(QUrl(OVTV_API + "profiles"))
                       .caller(this)
                       .timeout(12000)
                       .maximumResponseSize(8 * 1024 * 1024)
                       .header("Accept", "application/json");
    if (!this->etag_.isEmpty())
    {
        request = std::move(request).header("If-None-Match", this->etag_);
    }
    std::move(request)
        .onSuccess([this, generation](const NetworkResult &result) {
            if (generation != this->generation_ || result.status() != 200)
            {
                return;
            }
            this->apply(result.getData(), QString::fromUtf8(result.etag()));
        })
        .execute();
}

}  // namespace chatterino
