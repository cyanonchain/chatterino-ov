#include "providers/ovtv/OvtvAdmin.hpp"

#include "Application.hpp"
#include "common/network/NetworkRequest.hpp"
#include "common/network/NetworkResult.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "singletons/Settings.hpp"

#include <QJsonObject>

#include <tuple>

namespace chatterino {

OvtvAdmin *OvtvAdmin::instance()
{
    static auto *admin = new OvtvAdmin;
    return admin;
}

OvtvAdmin::OvtvAdmin()
{
    this->timer_.setInterval(60 * 1000);
    QObject::connect(&this->timer_, &QTimer::timeout, this, [this] {
        this->refresh();
    });
    this->timer_.start();

    std::ignore =
        getApp()->getAccounts()->twitch.currentUserChanged.connect([this] {
        this->key_.clear();
        this->uid_.clear();
        this->login_.clear();
        this->setAdmin(false);
        this->refresh();
    });

    QTimer::singleShot(0, this, [this] {
        this->refresh();
    });
}

bool OvtvAdmin::isAdmin() const
{
    return this->admin_;
}

QString OvtvAdmin::sessionKey() const
{
    return this->key_;
}

QString OvtvAdmin::login() const
{
    return this->login_;
}

QString OvtvAdmin::currentUid() const
{
    const auto account = getApp()->getAccounts()->twitch.getCurrent();
    if (!account || account->isAnon())
    {
        return {};
    }
    return account->getUserId();
}

void OvtvAdmin::setAdmin(bool admin)
{
    if (this->admin_ == admin)
    {
        return;
    }
    this->admin_ = admin;
    Q_EMIT this->changed();
}

void OvtvAdmin::adoptSession(const QString &key, const QString &uid, bool admin)
{
    if (uid != this->currentUid())
    {
        return;
    }
    this->key_ = key;
    this->uid_ = uid;
    this->login_ =
        getApp()->getAccounts()->twitch.getCurrent()->getUserName().toLower();
    this->setAdmin(admin && !key.isEmpty());
    Q_EMIT this->changed();
}

void OvtvAdmin::clearSession()
{
    this->key_.clear();
    this->setAdmin(false);
    Q_EMIT this->changed();
}

void OvtvAdmin::refresh()
{
    if (this->requestInFlight_)
    {
        return;
    }
    const auto uid = this->currentUid();
    if (uid.isEmpty())
    {
        this->key_.clear();
        this->setAdmin(false);
        return;
    }

    if (this->uid_ != uid || this->key_.isEmpty())
    {
        this->key_.clear();
        if (getSettings()->ovtvSessionUserId.getValue() == uid)
        {
            this->key_ = getSettings()->ovtvSessionKey.getValue();
        }
        this->uid_ = uid;
    }

    if (this->key_.isEmpty())
    {
        this->signIn();
        return;
    }
    this->checkSession();
}

void OvtvAdmin::checkSession()
{
    this->requestInFlight_ = true;
    const auto key = this->key_;
    const auto uid = this->uid_;
    NetworkRequest(QUrl(OVTV_API + QStringLiteral("me")))
        .caller(this)
        .followRedirects(false)
        .header("Authorization", QStringLiteral("Bearer ") + key)
        .timeout(12000)
        .onSuccess([this, key, uid](const NetworkResult &result) {
            if (key != this->key_ || uid != this->currentUid())
            {
                return;
            }
            const auto me = result.parseJson();
            if (me.value(QStringLiteral("uid")).toString() != uid)
            {
                this->setAdmin(false);
                return;
            }
            this->login_ = me.value(QStringLiteral("login")).toString();
            this->setAdmin(me.value(QStringLiteral("admin")).toBool());
        })
        .onError([this, key, uid](const NetworkResult &result) {
            if (key != this->key_ || uid != this->currentUid())
            {
                return;
            }
            if (result.status() == 401)
            {
                this->key_.clear();
                this->setAdmin(false);
                this->requestInFlight_ = false;
                this->signIn();
            }
        })
        .finally([this] {
            this->requestInFlight_ = false;
        })
        .execute();
}

void OvtvAdmin::signIn()
{
    const auto account = getApp()->getAccounts()->twitch.getCurrent();
    if (!account || account->isAnon())
    {
        return;
    }
    auto token = account->getOAuthToken();
    if (token.startsWith(QStringLiteral("oauth:"), Qt::CaseInsensitive))
    {
        token.remove(0, 6);
    }
    if (token.isEmpty())
    {
        this->setAdmin(false);
        return;
    }

    const auto uid = account->getUserId();
    this->requestInFlight_ = true;
    NetworkRequest(QUrl(OVTV_API + QStringLiteral("session/token")),
                   NetworkRequestType::Post)
        .caller(this)
        .followRedirects(false)
        .json(QJsonObject{{QStringLiteral("accessToken"), token}})
        .hideRequestBody()
        .timeout(12000)
        .onSuccess([this, uid](const NetworkResult &result) {
            if (uid != this->currentUid())
            {
                return;
            }
            const auto body = result.parseJson();
            const auto me = body.value(QStringLiteral("me")).toObject();
            const auto key = body.value(QStringLiteral("key")).toString();
            if (key.isEmpty() || me.value(QStringLiteral("uid")).toString() != uid)
            {
                this->setAdmin(false);
                return;
            }
            this->key_ = key;
            this->uid_ = uid;
            this->login_ = me.value(QStringLiteral("login")).toString();
            getSettings()->ovtvSessionKey = key;
            getSettings()->ovtvSessionUserId = uid;
            this->setAdmin(me.value(QStringLiteral("admin")).toBool());
            Q_EMIT this->changed();
        })
        .onError([this, uid](const NetworkResult &) {
            if (uid == this->currentUid())
            {
                this->setAdmin(false);
            }
        })
        .finally([this] {
            this->requestInFlight_ = false;
        })
        .execute();
}

}  // namespace chatterino
