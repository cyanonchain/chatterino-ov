#include "providers/ovtv/OvtvAdmin.hpp"

#include "Application.hpp"
#include "common/network/NetworkRequest.hpp"
#include "common/network/NetworkResult.hpp"
#include "singletons/Fonts.hpp"
#include "singletons/Theme.hpp"
#include "singletons/WindowManager.hpp"
#include "widgets/BaseWindow.hpp"
#include "widgets/Window.hpp"
#include "widgets/dialogs/OvtvPage.hpp"

#include <QFile>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace chatterino {
namespace {

const QRegularExpression &loginPattern()
{
    static const QRegularExpression pattern(
        QStringLiteral("^[a-z0-9_]{1,25}$"));
    return pattern;
}

class OvtvAdminDialog final : public BaseWindow
{
public:
    explicit OvtvAdminDialog(QWidget *parent)
        : BaseWindow({BaseWindow::EnableCustomFrame, BaseWindow::Dialog,
                      BaseWindow::DisableLayoutSave,
                      BaseWindow::BoundsCheckOnShow},
                     parent)
    {
        this->setAttribute(Qt::WA_DeleteOnClose);
        this->setWindowTitle(QStringLiteral("OVTV Admin"));
        this->setObjectName(QStringLiteral("VanityDialogRoot"));
        this->resize(1040, 720);

        auto *root = new QHBoxLayout(this->getLayoutContainer());
        root->setContentsMargins(10, 10, 10, 10);
        root->setSpacing(12);

        auto *left = new QVBoxLayout;
        left->setSpacing(6);
        auto *leftTitle = new QLabel(QStringLiteral("OVTV users"), this);
        leftTitle->setObjectName(QStringLiteral("VanitySectionTitle"));
        left->addWidget(leftTitle);

        this->search_ = new QLineEdit(this);
        this->search_->setObjectName(QStringLiteral("VanitySearch"));
        this->search_->setPlaceholderText(
            QStringLiteral("Search users or type a Twitch login"));
        this->search_->setClearButtonEnabled(true);
        left->addWidget(this->search_);

        this->users_ = new QListWidget(this);
        this->users_->setObjectName(QStringLiteral("VanityOrderList"));
        this->users_->setMinimumWidth(230);
        left->addWidget(this->users_, 1);

        this->openLogin_ = new QPushButton(QStringLiteral("Open login"), this);
        this->openLogin_->setToolTip(QStringLiteral(
            "Edit the Twitch login typed in the search box, even if that "
            "user has no OVTV profile yet"));
        left->addWidget(this->openLogin_);

        auto *refresh = new QPushButton(QStringLiteral("Refresh"), this);
        left->addWidget(refresh);
        root->addLayout(left, 0);

        this->editor_ = new OvtvPage(this, true);
        this->editor_->setMinimumWidth(560);
        root->addWidget(this->editor_, 1);

        connect(this->search_, &QLineEdit::textChanged, this,
                [this](const QString &text) {
                    this->filterUsers(text);
                });
        connect(this->search_, &QLineEdit::returnPressed, this, [this] {
            this->openTypedLogin();
        });
        connect(this->openLogin_, &QPushButton::clicked, this, [this] {
            this->openTypedLogin();
        });
        connect(refresh, &QPushButton::clicked, this, [this] {
            this->loadProfiles();
        });
        connect(this->users_, &QListWidget::currentItemChanged, this,
                [this](QListWidgetItem *current, QListWidgetItem *) {
                    if (current != nullptr)
                    {
                        this->selectLogin(
                            current->data(Qt::UserRole).toString());
                    }
                });
        connect(OvtvCosmetics::instance(), &OvtvCosmetics::changed, this,
                [this] {
                    this->fillUserList();
                });

        this->applyStyle();
        this->fillUserList();
        this->loadProfiles();
    }

    void selectLogin(const QString &login)
    {
        const auto normalized = login.trimmed().toLower();
        if (!loginPattern().match(normalized).hasMatch())
        {
            return;
        }
        this->selected_ = normalized;
        this->editor_->setAdminTarget(normalized);

        const QSignalBlocker blocker(this->users_);
        for (int i = 0; i < this->users_->count(); ++i)
        {
            auto *item = this->users_->item(i);
            if (item->data(Qt::UserRole).toString() == normalized)
            {
                this->users_->setCurrentItem(item);
                break;
            }
        }
    }

protected:
    void themeChangedEvent() override
    {
        BaseWindow::themeChangedEvent();
        this->applyStyle();
    }

    void scaleChangedEvent(float scale) override
    {
        BaseWindow::scaleChangedEvent(scale);
        this->applyStyle();
    }

private:
    void applyStyle()
    {
        const auto scale = this->scale();
        const auto background = getTheme()->window.background;
        const auto text = getTheme()->window.text;
        auto muted = text;
        muted.setAlpha(160);
        const auto section = getTheme()->splits.header.background;
        const auto input = getTheme()->splits.input.background;
        const auto border = getTheme()->splits.header.border;
        const auto accent = getTheme()->tabs.selected.backgrounds.regular;
        const auto accentText = getTheme()->tabs.selected.text;
        const int tabVerticalPadding = std::max(2, qRound(4 * scale));
        const int tabHorizontalPadding = qRound(9 * scale);

        this->setStyleSheet(
            QStringLiteral(R"(
                QWidget#VanityDialogRoot {
                    background: %1;
                    color: %2;
                }
                QWidget#VanityTabPage,
                QWidget#VanityConnectionRow,
                QWidget#VanityChoiceGridContent {
                    background: transparent;
                }
                QWidget#VanityTabPage QLabel,
                QLabel#VanitySectionTitle,
                QWidget#VanityDialogRoot QLabel {
                    color: %2;
                }
                QLabel#VanityHint {
                    color: %3;
                }
                QTabBar::tab {
                    background: %5;
                    color: %3;
                    border: 1px solid %4;
                    padding: %9px %10px;
                    margin-right: 1px;
                }
                QTabBar::tab:selected {
                    background: %6;
                    color: %7;
                    border-bottom: 2px solid %6;
                }
                QTabBar::tab:hover:!selected {
                    color: %2;
                    background: %8;
                }
                QScrollArea#VanityChoiceGrid,
                QListWidget#VanityOrderList {
                    background: %8;
                    color: %2;
                    border: 1px solid %4;
                    selection-background-color: %6;
                    selection-color: %7;
                }
                QLineEdit#VanitySearch {
                    background: %8;
                    color: %2;
                    border: 1px solid %4;
                    padding: 2px 5px;
                    selection-background-color: %6;
                    selection-color: %7;
                }
                QLineEdit#VanitySearch:focus {
                    border-color: %6;
                }
                QScrollArea#VanityChoiceGrid QScrollBar:vertical {
                    background: transparent;
                    width: 7px;
                    margin: 0;
                }
                QScrollArea#VanityChoiceGrid QScrollBar::handle:vertical {
                    background: %3;
                    min-height: 20px;
                }
                QScrollArea#VanityChoiceGrid QScrollBar::add-line:vertical,
                QScrollArea#VanityChoiceGrid QScrollBar::sub-line:vertical,
                QScrollArea#VanityChoiceGrid QScrollBar::add-page:vertical,
                QScrollArea#VanityChoiceGrid QScrollBar::sub-page:vertical {
                    background: transparent;
                    height: 0;
                }
                QPushButton {
                    background: %5;
                    color: %2;
                    border: 1px solid %4;
                    border-radius: 2px;
                    padding: 3px 8px;
                }
                QPushButton:hover:enabled {
                    background: %8;
                    border-color: %6;
                }
                QPushButton:pressed:enabled,
                QPushButton:checked {
                    background: %4;
                }
                QPushButton#VanitySaveButton {
                    background: %6;
                    color: %7;
                }
                QPushButton:disabled,
                QListWidget:disabled {
                    color: %3;
                }
            )")
                .arg(background.name(QColor::HexArgb), text.name(QColor::HexArgb),
                     muted.name(QColor::HexArgb), border.name(QColor::HexArgb),
                     section.name(QColor::HexArgb), accent.name(QColor::HexArgb),
                     accentText.name(QColor::HexArgb),
                     input.name(QColor::HexArgb))
                .arg(tabVerticalPadding)
                .arg(tabHorizontalPadding));

        const auto uiFont =
            getApp()->getFonts()->getFont(FontStyle::UiMedium, scale);
        const auto uiBoldFont =
            getApp()->getFonts()->getFont(FontStyle::UiMediumBold, scale);
        for (auto *widget : this->getLayoutContainer()->findChildren<QWidget *>())
        {
            widget->setFont(uiFont);
        }
        for (auto *label :
             this->findChildren<QLabel *>(QStringLiteral("VanitySectionTitle")))
        {
            label->setFont(uiBoldFont);
        }
        this->editor_->setUiScale(scale);
        this->editor_->updateVisibleTiles();
    }

    void fillUserList()
    {
        NetworkRequest(QUrl(OVTV_API + QStringLiteral("profiles")))
            .caller(this)
            .timeout(12000)
            .header("Accept", "application/json")
            .onSuccess([this](const NetworkResult &result) {
                if (result.status() && *result.status() != 200)
                {
                    return;
                }
                this->profiles_.clear();
                const auto rows = result.parseJson()
                                      .value(QStringLiteral("profiles"))
                                      .toArray();
                for (const auto &row : rows)
                {
                    const auto profile = OvtvProfile::parse(row.toObject());
                    if (!profile.login.isEmpty())
                    {
                        this->profiles_.push_back(profile);
                    }
                }
                this->rebuildList();
            })
            .execute();
    }

    void rebuildList()
    {
        const QSignalBlocker blocker(this->users_);
        this->users_->clear();
        for (const auto &profile : this->profiles_)
        {
            QString label = profile.login;
            if (!profile.displayName.isEmpty() &&
                profile.displayName.compare(profile.login,
                                            Qt::CaseInsensitive) != 0)
            {
                label += QStringLiteral("  (%1)").arg(profile.displayName);
            }
            auto *item = new QListWidgetItem(label, this->users_);
            item->setData(Qt::UserRole, profile.login);
            if (profile.login == this->selected_)
            {
                this->users_->setCurrentItem(item);
            }
        }
        this->filterUsers(this->search_->text());
    }

    void filterUsers(const QString &text)
    {
        const auto needle = text.trimmed();
        for (int i = 0; i < this->users_->count(); ++i)
        {
            auto *item = this->users_->item(i);
            item->setHidden(!needle.isEmpty() &&
                            !item->text().contains(needle,
                                                   Qt::CaseInsensitive));
        }
    }

    void openTypedLogin()
    {
        auto login = this->search_->text().trimmed().toLower();
        if (login.startsWith(QLatin1Char('@')))
        {
            login.remove(0, 1);
        }
        this->selectLogin(login);
    }

    void loadProfiles()
    {
        OvtvCosmetics::instance()->refresh();
        this->fillUserList();
    }

    QVector<OvtvProfile> profiles_;
    QString selected_;

    QLineEdit *search_{};
    QListWidget *users_{};
    QPushButton *openLogin_{};
    OvtvPage *editor_{};
};

QPointer<OvtvAdminDialog> openPanel;

}  // namespace

void showOvtvAdminPanel(QWidget *parent, const QString &login)
{
    if (!OvtvAdmin::instance()->isAdmin())
    {
        return;
    }

    QWidget *owner = parent;
    if (auto *app = tryGetApp(); app && app->getWindows())
    {
        owner = &app->getWindows()->getMainWindow();
    }

    if (!openPanel)
    {
        openPanel = new OvtvAdminDialog(owner);
    }
    if (!login.trimmed().isEmpty())
    {
        openPanel->selectLogin(login);
    }
    openPanel->show();
    openPanel->raise();
    openPanel->activateWindow();
}

}  // namespace chatterino
