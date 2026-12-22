#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

#include <memory>
#include <optional>
#include <shared_mutex>

namespace chatterino {

struct Emote;
inline const QString OVTV_API = QStringLiteral("https://api.ovtv.net/v1/");

struct OvtvProfile {
    QString uid;
    QString login;
    QString displayName;
    QString paint;
    QString badge;
    QString twitch;
    QString ffz;
    QString chatterino;

    static OvtvProfile parse(const QJsonObject &object);
    QJsonObject cosmetics() const;
    bool operator==(const OvtvProfile &) const = default;
};

std::shared_ptr<const Emote> ovtvBadge(const QString &id);

class OvtvCosmetics : public QObject
{
    Q_OBJECT

public:
    static OvtvCosmetics *instance();
    void start();

    std::optional<OvtvProfile> findLogin(const QString &login,
                                         const QString &uid = {}) const;
    void refresh();
    void apply(const QByteArray &body, const QString &etag);

Q_SIGNALS:
    void changed();

private:
    OvtvCosmetics();
    void preload(const OvtvProfile &profile);
    void refreshLoadedBadges();

    QTimer timer_;
    QTimer badgeRetry_;
    int badgeRetryAttempts_ = 0;
    QString etag_;
    quint64 generation_ = 0;
    QHash<QString, OvtvProfile> byLogin_;
    mutable std::shared_mutex mutex_;
};

}  // namespace chatterino
