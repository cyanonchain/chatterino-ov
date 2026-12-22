#pragma once

#include "providers/ovtv/OvtvCosmetics.hpp"

#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

class QWidget;

namespace chatterino {

/// Tracks the OVTV session of the current Twitch account and whether the
/// OVTV API reports that account as an administrator.
class OvtvAdmin : public QObject
{
    Q_OBJECT

public:
    static OvtvAdmin *instance();

    bool isAdmin() const;
    QString sessionKey() const;
    QString login() const;

    /// Check the saved session, signing in with the current Twitch login if
    /// the saved session is missing or expired.
    void refresh();
    void adoptSession(const QString &key, const QString &uid, bool admin);
    void clearSession();

Q_SIGNALS:
    void changed();

private:
    OvtvAdmin();
    void checkSession();
    void signIn();
    void setAdmin(bool admin);
    QString currentUid() const;

    QString key_;
    QString uid_;
    QString login_;
    bool admin_ = false;
    bool requestInFlight_ = false;
    QTimer timer_;
};

/// Opens the OVTV admin panel. If login is not empty, that user is selected.
void showOvtvAdminPanel(QWidget *parent, const QString &login = {});

}  // namespace chatterino
