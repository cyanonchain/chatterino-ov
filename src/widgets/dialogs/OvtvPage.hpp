#pragma once

#include "providers/ovtv/OvtvCosmetics.hpp"

#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QWidget>

class QButtonGroup;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabBar;

namespace chatterino {

class OvtvChoiceGrid;

class OvtvPage : public QWidget
{
    Q_OBJECT

public:
    explicit OvtvPage(QWidget *parent, bool adminEditor = false);
    /// Load another user's OVTV profile into the admin editor.
    void setAdminTarget(const QString &login);
    OvtvProfile selection() const;
    void setUiScale(float scale);
    void updateVisibleTiles(bool continuousOnly = false);
    void setOwnedPaints(QSet<QString> ids, bool ready);
    void setOwnedSevenTvBadges(QSet<QString> ids, bool ready);
    void setOwnedTwitchBadges(QSet<QString> ids, bool ready);

Q_SIGNALS:
    void previewChanged();

private:
    enum class Category {
        Paint,
        Badge,
        Twitch,
        Ffz,
        Chatterino,
    };

    void buildUi(const QJsonObject &catalog);
    void populate(const OvtvProfile &profile);
    void updateActions();
    void signIn();
    void save(bool reset);
    void showCategory(Category category);
    void populateCategory(Category category);
    void refreshOwnershipUi();
    bool categorySupportsOwnership(Category category) const;
    bool isOwned(Category category, const QString &key) const;
    void markDirty();
    void restoreSession();
    void storeSession();
    QString &slotFor(Category category);
    QString slotFor(Category category) const;
    QString catalogKey(Category category) const;
    QString searchPlaceholder(Category category) const;

    QString uid_;
    QString login_;
    QString key_;
    QString displayName_;
    QString paint_;
    QString badge_;
    QString twitch_;
    QString ffz_;
    QString chatterino_;
    QJsonObject catalog_;
    QSet<QString> ownedPaints_;
    QSet<QString> ownedBadges_;
    QSet<QString> ownedTwitch_;
    bool paintsReady_ = false;
    bool badgesReady_ = false;
    bool twitchReady_ = false;
    int ownershipFilter_ = 0;

    QLabel *status_{};
    QLineEdit *name_{};
    QLineEdit *search_{};
    QWidget *ownershipRow_{};
    QLabel *ownershipHint_{};
    QTabBar *categoryTabs_{};
    OvtvChoiceGrid *grid_{};
    QPushButton *signIn_{};
    QPushButton *publish_{};
    QPushButton *reset_{};
    QPushButton *refresh_{};
    Category category_ = Category::Paint;
    bool dirty_ = false;
    bool admin_ = false;
    bool adminEditor_ = false;
    QWidget *connectionRow_{};
    bool busy_ = false;
    float uiScale_ = 1.F;
};

}  // namespace chatterino
