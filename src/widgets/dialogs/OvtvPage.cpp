#include "widgets/dialogs/OvtvPage.hpp"

#include "Application.hpp"
#include "common/network/NetworkRequest.hpp"
#include "common/network/NetworkResult.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "messages/Emote.hpp"
#include "messages/Image.hpp"
#include "providers/ovtv/OvtvAdmin.hpp"
#include "providers/seventv/SeventvBadges.hpp"
#include "providers/seventv/SeventvPaints.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "singletons/Fonts.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QFile>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QLineEdit>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace chatterino {

enum class OvtvTileKind {
    Paint,
    Badge,
};

struct OvtvChoice {
    QString key;
    QString name;
    bool owned = false;
};

class OvtvChoiceTile final : public QAbstractButton
{
public:
    OvtvChoiceTile(OvtvChoice choice, OvtvTileKind kind, QString previewText,
                   QColor previewColor, QWidget *parent = nullptr)
        : QAbstractButton(parent)
        , choice_(std::move(choice))
        , kind_(kind)
        , previewText_(std::move(previewText))
        , previewColor_(std::move(previewColor))
    {
        this->setCursor(Qt::PointingHandCursor);
        this->setMouseTracking(true);
        this->setCheckable(true);
        this->setFocusPolicy(Qt::StrongFocus);
        this->setAccessibleName(this->choice_.name);
        this->setToolTip(this->choice_.name);
        this->setFixedSize(kind == OvtvTileKind::Paint ? QSize{96, 46}
                                                       : QSize{72, 58});
        if (kind == OvtvTileKind::Badge && !this->choice_.key.isEmpty())
        {
            if (auto badge = ovtvBadge(this->choice_.key))
            {
                this->image_ = badge->images.getImage1();
            }
            else if (!this->choice_.key.startsWith(QStringLiteral("twitch:")) &&
                     !this->choice_.key.startsWith(QStringLiteral("ffz:")) &&
                     !this->choice_.key.startsWith(
                         QStringLiteral("chatterino:")))
            {
                getApp()->getSeventvBadges()->loadBadgeByID(this->choice_.key);
            }
        }
    }

    const QString &key() const
    {
        return this->choice_.key;
    }

    bool owned() const
    {
        return this->choice_.owned;
    }

    QString searchableText() const
    {
        return this->choice_.name + QChar(' ') + this->choice_.key;
    }

    void setUiScale(float scale)
    {
        this->uiScale_ = scale;
        this->paintPreviewCache_ = {};
        this->update();
    }

    void setSelected(bool selected)
    {
        this->setChecked(selected);
    }

    void setTileSize(int width, int height)
    {
        if (this->width() == width && this->height() == height)
        {
            return;
        }
        this->paintPreviewCache_ = {};
        this->setFixedSize(width, height);
    }

    void setPaintPreview(const QString &text, const QColor &color)
    {
        if (this->previewText_ == text && this->previewColor_ == color)
        {
            return;
        }
        this->previewText_ = text;
        this->previewColor_ = color;
        this->paintPreviewCache_ = {};
        this->update();
    }

    void invalidateVisual()
    {
        this->paintPreviewCache_ = {};
        if (this->kind_ == OvtvTileKind::Badge && this->image_ == nullptr &&
            !this->choice_.key.isEmpty())
        {
            if (auto badge = ovtvBadge(this->choice_.key))
            {
                this->image_ = badge->images.getImage1();
            }
        }
        this->update();
    }

    bool needsContinuousRepaint() const
    {
        if (this->kind_ == OvtvTileKind::Badge)
        {
            return this->image_ != nullptr &&
                   ((!this->image_->loaded() && !this->image_->isEmpty()) ||
                    this->image_->animated());
        }
        if (this->choice_.key.isEmpty())
        {
            return false;
        }
        const auto paint =
            getApp()->getSeventvPaints()->getPaintByID(this->choice_.key);
        if (paint)
        {
            return (!paint->loaded() && !paint->failed()) || paint->animated();
        }
        return getApp()->getSeventvPaints()->getPaintLoadStatus(
                   this->choice_.key) == SeventvPaintLoadStatus::Loading;
    }

protected:
    void enterEvent(QEnterEvent *) override
    {
        this->hovered_ = true;
        this->update();
    }

    void leaveEvent(QEvent *) override
    {
        this->hovered_ = false;
        this->update();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.scale(this->uiScale_, this->uiScale_);
        const int width = qRound(this->width() / this->uiScale_);
        const int height = qRound(this->height() / this->uiScale_);

        auto background = getTheme()->splits.input.background;
        const auto border = getTheme()->splits.header.border;
        const auto accent = getTheme()->tabs.selected.backgrounds.regular;
        const auto text = getTheme()->window.text;
        auto muted = text;
        muted.setAlpha(155);
        if (this->isChecked())
        {
            background = accent;
            background.setAlpha(getTheme()->isLightTheme() ? 46 : 60);
        }
        else if (this->hovered_)
        {
            background = getTheme()->splits.header.background;
        }
        painter.fillRect(QRect(0, 0, width, height), background);
        painter.setPen(QPen(this->isChecked() ? accent : border,
                            this->isChecked() ? 2 : 1));
        painter.drawRect(QRect(0, 0, width, height).adjusted(0, 0, -1, -1));

        if (this->kind_ == OvtvTileKind::Badge)
        {
            const QRect imageRect{(width - 27) / 2, 4, 27, 27};
            if (this->choice_.key.isEmpty())
            {
                const QRectF symbolRect =
                    QRectF(imageRect).adjusted(5.5, 5.5, -5.5, -5.5);
                QPen symbolPen(text, 1.5);
                symbolPen.setCapStyle(Qt::RoundCap);
                painter.setPen(symbolPen);
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(symbolRect);
                painter.drawLine(symbolRect.topRight(),
                                 symbolRect.bottomLeft());
            }
            else
            {
                if (this->image_ == nullptr)
                {
                    if (auto badge = ovtvBadge(this->choice_.key))
                    {
                        this->image_ = badge->images.getImage1();
                    }
                }
                if (this->image_)
                {
                    const auto pixmap = this->image_->pixmapOrLoad();
                    if (pixmap && !pixmap->isNull())
                    {
                        painter.drawPixmap(imageRect, *pixmap, pixmap->rect());
                    }
                }
            }

            auto labelFont = this->font();
            labelFont.setPixelSize(11);
            painter.setFont(labelFont);
            painter.setPen(this->isChecked() ? text : muted);
            const QFontMetrics metrics(labelFont);
            const auto label =
                metrics.elidedText(this->choice_.name, Qt::ElideRight, width - 8);
            painter.drawText(QRect{4, 34, width - 8, 18},
                             Qt::AlignHCenter | Qt::AlignTop, label);
            return;
        }

        auto sampleFont = makeResolvedFont(this->font(), QFont::Bold);
        sampleFont.setPixelSize(14);
        painter.setFont(sampleFont);
        const QFontMetricsF sampleMetrics(sampleFont);
        const QRectF sampleRect{4.0, 2.0, width - 8.0, 23.0};

        if (this->choice_.key.isEmpty())
        {
            painter.setPen(this->previewColor_.isValid() ? this->previewColor_
                                                         : text);
            painter.drawText(sampleRect, Qt::AlignCenter, this->previewText_);
        }
        else
        {
            const auto paint =
                getApp()->getSeventvPaints()->getPaintByID(this->choice_.key);
            if (paint)
            {
                paint->ensureLoaded();
            }
            else
            {
                getApp()->getSeventvPaints()->loadPaintByID(this->choice_.key);
            }
            if (paint && paint->loaded())
            {
                const auto margins = paint->getShadowMargins(0.8F);
                const QSizeF textSize(
                    sampleMetrics.horizontalAdvance(this->previewText_),
                    sampleMetrics.height());
                const QSizeF canvasSize(
                    textSize.width() + margins.left() + margins.right(),
                    textSize.height() + margins.top() + margins.bottom());
                const auto dpr = this->devicePixelRatioF() * this->uiScale_;
                if (this->paintPreviewCache_.isNull() || paint->animated() ||
                    !qFuzzyCompare(this->paintPreviewDpr_, dpr))
                {
                    this->paintPreviewCache_ = paint->getPixmap(
                        this->previewText_, sampleFont, this->previewColor_,
                        canvasSize, 0.8F, dpr, margins, false);
                    this->paintPreviewDpr_ = dpr;
                }
                const qreal textTop =
                    sampleRect.top() +
                    (sampleRect.height() - textSize.height()) / 2.0;
                const qreal textLeft =
                    sampleRect.left() +
                    (sampleRect.width() - textSize.width()) / 2.0;
                painter.drawPixmap(
                    QPointF{textLeft - margins.left(), textTop - margins.top()},
                    this->paintPreviewCache_);
            }
            else
            {
                painter.setPen(muted);
                painter.drawText(sampleRect, Qt::AlignCenter,
                                 this->previewText_);
            }
        }

        auto labelFont = this->font();
        labelFont.setPixelSize(10);
        painter.setFont(labelFont);
        painter.setPen(muted);
        const QFontMetrics labelMetrics(labelFont);
        const auto label =
            labelMetrics.elidedText(this->choice_.name, Qt::ElideRight, width - 8);
        painter.drawText(QRect{4, 28, width - 8, 15}, Qt::AlignCenter, label);
    }

private:
    OvtvChoice choice_;
    OvtvTileKind kind_;
    QString previewText_;
    QColor previewColor_;
    ImagePtr image_;
    QPixmap paintPreviewCache_;
    qreal paintPreviewDpr_ = 0.0;
    bool hovered_ = false;
    float uiScale_ = 1.F;
};

class OvtvChoiceGrid final : public QScrollArea
{
public:
    OvtvChoiceGrid(OvtvTileKind kind, int columns, QWidget *parent = nullptr)
        : QScrollArea(parent)
        , kind_(kind)
        , preferredColumns_(columns)
    {
        this->setObjectName(QStringLiteral("VanityChoiceGrid"));
        this->setFrameShape(QFrame::NoFrame);
        this->setWidgetResizable(true);
        this->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        this->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        this->content_ = new QWidget(this);
        this->content_->setObjectName(
            QStringLiteral("VanityChoiceGridContent"));
        this->grid_ = new QGridLayout(this->content_);
        this->grid_->setContentsMargins(2, 2, 2, 2);
        this->grid_->setSpacing(4);
        this->grid_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        this->setWidget(this->content_);
        this->ownedHeader_ = new QLabel(QStringLiteral("Owned"), this->content_);
        this->ownedHeader_->setObjectName(QStringLiteral("VanitySectionTitle"));
        this->unownedHeader_ =
            new QLabel(QStringLiteral("Unowned"), this->content_);
        this->unownedHeader_->setObjectName(
            QStringLiteral("VanitySectionTitle"));
        this->ownedHeader_->hide();
        this->unownedHeader_->hide();
    }

    void setGroupByOwnership(bool enabled)
    {
        this->groupByOwnership_ = enabled;
        this->applyFilter();
    }

    void setOwnershipFilter(int filter)
    {
        this->ownershipFilter_ = filter;
        this->applyFilter();
    }

    void setKind(OvtvTileKind kind)
    {
        this->kind_ = kind;
    }

    void setChoices(QVector<OvtvChoice> choices, const QString &selected,
                    const QString &previewText, const QColor &previewColor)
    {
        while (auto *item = this->grid_->takeAt(0))
        {
            delete item;
        }
        qDeleteAll(this->tiles_);
        this->tiles_.clear();
        this->selected_ = selected;
        for (auto &choice : choices)
        {
            auto *tile =
                new OvtvChoiceTile(std::move(choice), this->kind_, previewText,
                                   previewColor, this->content_);
            tile->setUiScale(this->uiScale_);
            tile->setSelected(tile->key() == this->selected_);
            QObject::connect(tile, &QAbstractButton::clicked, this,
                             [this, tile] {
                                 this->setSelected(tile->key());
                                 if (this->selectionChanged)
                                 {
                                     this->selectionChanged(tile->key());
                                 }
                             });
            this->tiles_.push_back(tile);
        }
        this->applyFilter();
    }

    void setUiScale(float scale)
    {
        if (this->uiScale_ == scale)
        {
            return;
        }
        this->uiScale_ = scale;
        this->grid_->setSpacing(qRound(4 * scale));
        for (auto *tile : this->tiles_)
        {
            tile->setUiScale(scale);
        }
        this->applyFilter();
    }

    void setSelected(const QString &selected)
    {
        this->selected_ = selected;
        for (auto *tile : this->tiles_)
        {
            tile->setSelected(tile->key() == selected);
        }
    }

    void setPaintPreview(const QString &text, const QColor &color)
    {
        for (auto *tile : this->tiles_)
        {
            tile->setPaintPreview(text, color);
        }
    }

    void setFilter(QString filter)
    {
        this->filter_ = filter.trimmed();
        this->applyFilter();
    }

    void updateVisibleTiles(bool continuousOnly = false)
    {
        for (auto *tile : this->tiles_)
        {
            if (tile->isVisible() &&
                (!continuousOnly || tile->needsContinuousRepaint()))
            {
                tile->invalidateVisual();
            }
        }
    }

    bool hasVisibleContinuousTiles() const
    {
        return std::ranges::any_of(this->tiles_, [](const auto *tile) {
            return tile->isVisible() && tile->needsContinuousRepaint();
        });
    }

    std::function<void(const QString &)> selectionChanged;

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QScrollArea::resizeEvent(event);
        this->applyFilter();
    }

private:
    void applyFilter()
    {
        if (this->reflowing_)
        {
            return;
        }
        this->reflowing_ = true;
        while (auto *item = this->grid_->takeAt(0))
        {
            delete item;
        }
        const int spacing = this->grid_->horizontalSpacing();
        const int availableWidth = std::max(1, this->viewport()->width() - 4);
        const int minimumTileWidth =
            qRound((this->kind_ == OvtvTileKind::Paint ? 86 : 64) *
                   this->uiScale_);
        const int fittingColumns = std::max(
            1, (availableWidth + spacing) / (minimumTileWidth + spacing));
        const int columns =
            std::max(1, std::min(this->preferredColumns_, fittingColumns));
        const int tileWidth =
            std::max(1, (availableWidth - spacing * (columns - 1)) / columns);
        const int tileHeight =
            qRound((this->kind_ == OvtvTileKind::Paint ? 46 : 58) *
                   this->uiScale_);
        QVector<OvtvChoiceTile *> neutral;
        QVector<OvtvChoiceTile *> owned;
        QVector<OvtvChoiceTile *> unowned;
        for (auto *tile : this->tiles_)
        {
            const bool matchesSearch =
                this->filter_.isEmpty() ||
                tile->searchableText().contains(this->filter_,
                                                Qt::CaseInsensitive);
            const bool keepOwnership =
                !this->groupByOwnership_ || this->ownershipFilter_ == 0 ||
                tile->key().isEmpty() ||
                (this->ownershipFilter_ == 1 && tile->owned()) ||
                (this->ownershipFilter_ == 2 && !tile->owned());
            const bool visible = matchesSearch && keepOwnership;
            tile->setVisible(visible);
            if (!visible)
            {
                continue;
            }
            tile->setTileSize(tileWidth, tileHeight);
            if (tile->key().isEmpty())
            {
                neutral.push_back(tile);
            }
            else if (this->groupByOwnership_ && tile->owned())
            {
                owned.push_back(tile);
            }
            else
            {
                unowned.push_back(tile);
            }
        }

        int row = 0;
        const auto place =
            [&](QLabel *header, const QVector<OvtvChoiceTile *> &group,
                bool showHeader) {
                if (header != nullptr)
                {
                    header->setVisible(showHeader && !group.isEmpty());
                    if (header->isVisible())
                    {
                        this->grid_->addWidget(header, row, 0, 1, columns);
                        ++row;
                    }
                }
                for (int index = 0; index < group.size(); ++index)
                {
                    this->grid_->addWidget(group.at(index),
                                           row + index / columns,
                                           index % columns);
                }
                if (!group.isEmpty())
                {
                    row += (group.size() + columns - 1) / columns;
                }
            };
        place(nullptr, neutral, false);
        const bool split = this->groupByOwnership_ &&
                           (this->ownershipFilter_ == 0 ||
                            this->ownershipFilter_ == 1);
        const bool splitUnowned = this->groupByOwnership_ &&
                                  (this->ownershipFilter_ == 0 ||
                                   this->ownershipFilter_ == 2);
        place(this->ownedHeader_, owned, split);
        if (!this->groupByOwnership_)
        {
            place(nullptr, unowned, false);
            this->unownedHeader_->hide();
        }
        else
        {
            place(this->unownedHeader_, unowned, splitUnowned);
        }
        this->reflowing_ = false;
    }

    OvtvTileKind kind_;
    int preferredColumns_;
    QWidget *content_{};
    QGridLayout *grid_{};
    QVector<OvtvChoiceTile *> tiles_;
    QString selected_;
    QString filter_;
    QLabel *ownedHeader_{};
    QLabel *unownedHeader_{};
    bool groupByOwnership_ = false;
    int ownershipFilter_ = 0;
    bool reflowing_ = false;
    float uiScale_ = 1.F;
};

OvtvPage::OvtvPage(QWidget *parent, bool adminEditor)
    : QWidget(parent)
    , adminEditor_(adminEditor)
{
    const auto account = getApp()->getAccounts()->twitch.getCurrent();
    this->login_ = account->getUserName().toLower();
    this->uid_ = account->getUserId();
    if (this->adminEditor_)
    {
        this->login_.clear();
        this->uid_.clear();
    }
    this->setObjectName(QStringLiteral("VanityTabPage"));

    QFile file(QStringLiteral(":/ovtv/catalog.json"));
    this->catalog_ = file.open(QIODevice::ReadOnly)
                         ? QJsonDocument::fromJson(file.readAll()).object()
                         : QJsonObject{};
    this->buildUi(this->catalog_);

    auto reload = [this] {
        if (!this->dirty_ && !this->busy_ &&
            (!this->adminEditor_ || !this->login_.isEmpty()))
        {
            this->populate(OvtvCosmetics::instance()
                               ->findLogin(this->login_, this->uid_)
                               .value_or(OvtvProfile{}));
        }
    };
    connect(OvtvCosmetics::instance(), &OvtvCosmetics::changed, this, reload);
    connect(OvtvAdmin::instance(), &OvtvAdmin::changed, this, [this] {
        this->updateActions();
    });
    OvtvAdmin::instance()->refresh();
    reload();

    if (this->catalog_.isEmpty())
    {
        this->status_->setText(QStringLiteral("OVTV catalog unavailable."));
        this->setEnabled(false);
    }

    auto *timer = new QTimer(this);
    timer->setInterval(33);
    connect(timer, &QTimer::timeout, this, [this] {
        if (this->isVisible() && this->grid_ != nullptr &&
            this->grid_->hasVisibleContinuousTiles())
        {
            this->grid_->updateVisibleTiles(true);
        }
    });
    timer->start();
}

void OvtvPage::buildUi(const QJsonObject & /*catalog*/)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(7, 7, 7, 7);
    layout->setSpacing(5);

    auto *rowWidget = new QWidget(this);
    this->connectionRow_ = rowWidget;
    rowWidget->setObjectName(QStringLiteral("VanityConnectionRow"));
    auto *row = new QHBoxLayout(rowWidget);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);

    auto *textStack = new QVBoxLayout;
    textStack->setContentsMargins(0, 0, 0, 0);
    textStack->setSpacing(2);
    auto *title = new QLabel(QStringLiteral("OVTV"), rowWidget);
    title->setObjectName(QStringLiteral("VanitySectionTitle"));
    textStack->addWidget(title);
    this->status_ = new QLabel(rowWidget);
    this->status_->setObjectName(QStringLiteral("VanityHint"));
    this->status_->setTextFormat(Qt::PlainText);
    this->status_->setWordWrap(true);
    this->status_->setText(QStringLiteral("Sign in to publish a look."));
    textStack->addWidget(this->status_);
    row->addLayout(textStack, 1);

    this->signIn_ = new QPushButton(QStringLiteral("Sign in"), rowWidget);
    this->publish_ = new QPushButton(QStringLiteral("Publish"), rowWidget);
    this->publish_->setObjectName(QStringLiteral("VanitySaveButton"));
    this->reset_ = new QPushButton(QStringLiteral("Reset"), rowWidget);
    this->reset_->setToolTip(
        QStringLiteral("Delete your public look and restore native cosmetics"));
    this->refresh_ = new QPushButton(QStringLiteral("Refresh"), rowWidget);
    this->refresh_->setToolTip(QStringLiteral("Reload paint and badge previews"));
    row->addWidget(this->signIn_, 0, Qt::AlignTop);
    row->addWidget(this->refresh_, 0, Qt::AlignTop);
    row->addWidget(this->publish_, 0, Qt::AlignTop);
    row->addWidget(this->reset_, 0, Qt::AlignTop);
    layout->addWidget(rowWidget);

    auto *nameRow = new QHBoxLayout;
    nameRow->setContentsMargins(0, 0, 0, 0);
    auto *nameLabel = new QLabel(QStringLiteral("Display name"), this);
    nameLabel->setObjectName(QStringLiteral("VanitySectionTitle"));
    this->name_ = new QLineEdit(this);
    this->name_->setObjectName(QStringLiteral("VanitySearch"));
    this->name_->setPlaceholderText(this->login_);
    this->name_->setMaxLength(64);
    this->name_->setReadOnly(true);
    this->name_->setToolTip(
        QStringLiteral("Only OVTV administrators can change display names."));
    nameRow->addWidget(nameLabel);
    nameRow->addWidget(this->name_, 1);
    layout->addLayout(nameRow);

    this->categoryTabs_ = new QTabBar(this);
    this->categoryTabs_->setExpanding(false);
    this->categoryTabs_->setDrawBase(false);
    this->categoryTabs_->addTab(QStringLiteral("Paint"));
    this->categoryTabs_->addTab(QStringLiteral("Badge"));
    this->categoryTabs_->addTab(QStringLiteral("Twitch"));
    this->categoryTabs_->addTab(QStringLiteral("FFZ"));
    this->categoryTabs_->addTab(QStringLiteral("Chatterino"));
    layout->addWidget(this->categoryTabs_);

    this->ownershipRow_ = new QWidget(this);
    auto *ownershipLayout = new QHBoxLayout(this->ownershipRow_);
    ownershipLayout->setContentsMargins(0, 0, 0, 0);
    ownershipLayout->setSpacing(4);
    auto *ownershipGroup = new QButtonGroup(this->ownershipRow_);
    ownershipGroup->setExclusive(true);
    const QStringList ownershipLabels{QStringLiteral("All"),
                                      QStringLiteral("Owned"),
                                      QStringLiteral("Unowned")};
    for (int index = 0; index < ownershipLabels.size(); ++index)
    {
        auto *button =
            new QPushButton(ownershipLabels.at(index), this->ownershipRow_);
        button->setCheckable(true);
        button->setChecked(index == 0);
        ownershipGroup->addButton(button, index);
        ownershipLayout->addWidget(button);
    }
    this->ownershipHint_ = new QLabel(this->ownershipRow_);
    this->ownershipHint_->setObjectName(QStringLiteral("VanityHint"));
    this->ownershipHint_->setWordWrap(true);
    ownershipLayout->addWidget(this->ownershipHint_, 1);
    layout->addWidget(this->ownershipRow_);
    connect(ownershipGroup, &QButtonGroup::idClicked, this, [this](int id) {
        this->ownershipFilter_ = id;
        this->grid_->setOwnershipFilter(id);
    });

    this->search_ = new QLineEdit(this);
    this->search_->setObjectName(QStringLiteral("VanitySearch"));
    this->search_->setPlaceholderText(QStringLiteral("Search paints"));
    this->search_->setClearButtonEnabled(true);
    this->search_->setFixedHeight(25);
    layout->addWidget(this->search_);

    this->grid_ = new OvtvChoiceGrid(OvtvTileKind::Paint, 4, this);
    this->grid_->selectionChanged = [this](const QString &key) {
        this->slotFor(this->category_) = key;
        this->markDirty();
        if (this->category_ == Category::Paint && !key.isEmpty())
        {
            getApp()->getSeventvPaints()->loadPaintByID(key);
        }
        if (this->category_ == Category::Badge && !key.isEmpty())
        {
            getApp()->getSeventvBadges()->loadBadgeByID(key);
        }
        Q_EMIT this->previewChanged();
    };
    layout->addWidget(this->grid_, 1);

    connect(this->name_, &QLineEdit::textEdited, this, [this] {
        this->displayName_ = this->name_->text();
        this->markDirty();
        this->grid_->setPaintPreview(
            this->displayName_.isEmpty() ? this->login_ : this->displayName_,
            QColor());
        Q_EMIT this->previewChanged();
    });
    connect(this->search_, &QLineEdit::textChanged, this,
            [this](const QString &text) {
                this->grid_->setFilter(text);
            });
    connect(this->categoryTabs_, &QTabBar::currentChanged, this, [this](int index) {
        this->showCategory(static_cast<Category>(index));
    });
    connect(this->signIn_, &QPushButton::clicked, this, &OvtvPage::signIn);
    connect(this->publish_, &QPushButton::clicked, this, [this] {
        this->save(false);
    });
    connect(this->reset_, &QPushButton::clicked, this, [this] {
        this->save(true);
    });
    connect(this->refresh_, &QPushButton::clicked, this, [this] {
        this->populateCategory(this->category_);
        Q_EMIT this->previewChanged();
    });

    if (this->adminEditor_)
    {
        this->signIn_->hide();
        this->publish_->setText(QStringLiteral("Save"));
        this->reset_->setText(QStringLiteral("Reset profile"));
        this->reset_->setToolTip(QStringLiteral(
            "Delete this user's OVTV profile, including the display name"));
        title->setText(QStringLiteral("Select a user"));
        this->status_->setText(QStringLiteral(
            "Choose a user to edit their OVTV display name and cosmetics."));
        this->name_->setPlaceholderText(
            QStringLiteral("Leave empty to use the Twitch name"));
    }
    else
    {
        this->restoreSession();
    }
    this->showCategory(Category::Paint);
}

void OvtvPage::setAdminTarget(const QString &login)
{
    if (!this->adminEditor_)
    {
        return;
    }
    this->login_ = login.trimmed().toLower();
    this->uid_.clear();
    const auto profile = OvtvCosmetics::instance()->findLogin(this->login_);
    if (profile)
    {
        this->uid_ = profile->uid;
    }
    if (auto *title = this->connectionRow_->findChild<QLabel *>(
            QStringLiteral("VanitySectionTitle")))
    {
        title->setText(this->login_.isEmpty()
                           ? QStringLiteral("Select a user")
                           : QStringLiteral("Editing %1").arg(this->login_));
    }
    this->populate(profile.value_or(OvtvProfile{}));
    if (this->login_.isEmpty())
    {
        this->status_->setText(QStringLiteral(
            "Choose a user to edit their OVTV display name and cosmetics."));
    }
    else if (!profile)
    {
        this->status_->setText(
            QStringLiteral("%1 has no OVTV profile yet.").arg(this->login_));
    }
    else
    {
        this->status_->setText(
            QStringLiteral("Editing the OVTV profile for %1.").arg(this->login_));
    }
    this->updateActions();
}

void OvtvPage::restoreSession()
{
    if (getSettings()->ovtvSessionUserId.getValue() != this->uid_)
    {
        return;
    }
    this->key_ = getSettings()->ovtvSessionKey.getValue();
    if (!this->key_.isEmpty())
    {
        OvtvAdmin::instance()->refresh();
        this->status_->setText(
            QStringLiteral("Connected as %1.").arg(this->login_));
        this->updateActions();
    }
}

void OvtvPage::storeSession()
{
    getSettings()->ovtvSessionKey = this->key_;
    getSettings()->ovtvSessionUserId =
        this->key_.isEmpty() ? QString{} : this->uid_;
}

void OvtvPage::setUiScale(float scale)
{
    this->uiScale_ = scale;
    if (this->grid_ != nullptr)
    {
        this->grid_->setUiScale(scale);
    }
}

void OvtvPage::updateVisibleTiles(bool continuousOnly)
{
    if (this->grid_ != nullptr)
    {
        this->grid_->updateVisibleTiles(continuousOnly);
    }
}

void OvtvPage::markDirty()
{
    this->dirty_ = true;
    this->updateActions();
}

QString &OvtvPage::slotFor(Category category)
{
    switch (category)
    {
        case Category::Paint:
            return this->paint_;
        case Category::Badge:
            return this->badge_;
        case Category::Twitch:
            return this->twitch_;
        case Category::Ffz:
            return this->ffz_;
        case Category::Chatterino:
            return this->chatterino_;
    }
    return this->paint_;
}

QString OvtvPage::slotFor(Category category) const
{
    switch (category)
    {
        case Category::Paint:
            return this->paint_;
        case Category::Badge:
            return this->badge_;
        case Category::Twitch:
            return this->twitch_;
        case Category::Ffz:
            return this->ffz_;
        case Category::Chatterino:
            return this->chatterino_;
    }
    return {};
}

QString OvtvPage::catalogKey(Category category) const
{
    switch (category)
    {
        case Category::Paint:
            return QStringLiteral("paints");
        case Category::Badge:
            return QStringLiteral("badges");
        case Category::Twitch:
            return QStringLiteral("twitch");
        case Category::Ffz:
            return QStringLiteral("ffz");
        case Category::Chatterino:
            return QStringLiteral("chatterino");
    }
    return {};
}

QString OvtvPage::searchPlaceholder(Category category) const
{
    switch (category)
    {
        case Category::Paint:
            return QStringLiteral("Search paints");
        case Category::Badge:
            return QStringLiteral("Search 7TV badges");
        case Category::Twitch:
            return QStringLiteral("Search Twitch badges");
        case Category::Ffz:
            return QStringLiteral("Search FFZ badges");
        case Category::Chatterino:
            return QStringLiteral("Search Chatterino badges");
    }
    return QStringLiteral("Search");
}

void OvtvPage::showCategory(Category category)
{
    this->category_ = category;
    const QSignalBlocker blocker(this->search_);
    this->search_->clear();
    this->search_->setPlaceholderText(this->searchPlaceholder(category));
    this->grid_->setKind(category == Category::Paint ? OvtvTileKind::Paint
                                                     : OvtvTileKind::Badge);
    this->refreshOwnershipUi();
    this->populateCategory(category);
}

bool OvtvPage::categorySupportsOwnership(Category category) const
{
    return category == Category::Paint || category == Category::Badge ||
           category == Category::Twitch;
}

bool OvtvPage::isOwned(Category category, const QString &key) const
{
    if (key.isEmpty())
    {
        return false;
    }
    switch (category)
    {
        case Category::Paint:
            return this->ownedPaints_.contains(
                SeventvPaints::normalizePaintID(key));
        case Category::Badge:
            return this->ownedBadges_.contains(key);
        case Category::Twitch:
            return this->ownedTwitch_.contains(key.toLower());
        case Category::Ffz:
        case Category::Chatterino:
            return false;
    }
    return false;
}

void OvtvPage::refreshOwnershipUi()
{
    const bool supported = this->categorySupportsOwnership(this->category_);
    this->ownershipRow_->setVisible(supported);
    this->grid_->setGroupByOwnership(supported);
    this->grid_->setOwnershipFilter(supported ? this->ownershipFilter_ : 0);
    if (!supported)
    {
        return;
    }
    if (this->category_ == Category::Paint)
    {
        this->ownershipHint_->setText(
            this->paintsReady_
                ? QStringLiteral("Owned matches your 7TV paints.")
                : QStringLiteral("Connect 7TV to mark paints you own."));
    }
    else if (this->category_ == Category::Badge)
    {
        this->ownershipHint_->setText(
            this->badgesReady_
                ? QStringLiteral("Owned matches your 7TV badges.")
                : QStringLiteral("Connect 7TV to mark badges you own."));
    }
    else
    {
        this->ownershipHint_->setText(
            this->twitchReady_
                ? QStringLiteral("Owned matches Twitch badges on this account.")
                : QStringLiteral("Loading Twitch badges for this account."));
    }
}

void OvtvPage::setOwnedPaints(QSet<QString> ids, bool ready)
{
    QSet<QString> normalized;
    for (const auto &id : ids)
    {
        normalized.insert(SeventvPaints::normalizePaintID(id));
    }
    this->ownedPaints_ = std::move(normalized);
    this->paintsReady_ = ready;
    if (this->category_ == Category::Paint)
    {
        this->refreshOwnershipUi();
        this->populateCategory(this->category_);
    }
}

void OvtvPage::setOwnedSevenTvBadges(QSet<QString> ids, bool ready)
{
    this->ownedBadges_ = std::move(ids);
    this->badgesReady_ = ready;
    if (this->category_ == Category::Badge)
    {
        this->refreshOwnershipUi();
        this->populateCategory(this->category_);
    }
}

void OvtvPage::setOwnedTwitchBadges(QSet<QString> ids, bool ready)
{
    QSet<QString> normalized;
    for (const auto &id : ids)
    {
        normalized.insert(id.toLower());
    }
    this->ownedTwitch_ = std::move(normalized);
    this->twitchReady_ = ready;
    if (this->category_ == Category::Twitch)
    {
        this->refreshOwnershipUi();
        this->populateCategory(this->category_);
    }
}

void OvtvPage::populateCategory(Category category)
{
    QVector<OvtvChoice> choices;
    const auto noneName = category == Category::Paint
                              ? QStringLiteral("No paint")
                              : QStringLiteral("None");
    choices.push_back({{}, noneName});

    const auto entries = this->catalog_.value(this->catalogKey(category)).toObject();
    choices.reserve(entries.size() + 1);
    for (auto it = entries.begin(); it != entries.end(); ++it)
    {
        choices.push_back(
            {it.key(), it.value().toString(), this->isOwned(category, it.key())});
    }
    std::ranges::sort(choices, [](const OvtvChoice &left, const OvtvChoice &right) {
        if (left.key.isEmpty() != right.key.isEmpty())
        {
            return left.key.isEmpty();
        }
        return QString::localeAwareCompare(left.name, right.name) < 0;
    });

    const auto selected = this->slotFor(category);
    if (!selected.isEmpty() &&
        std::ranges::none_of(choices, [&](const OvtvChoice &choice) {
            return choice.key == selected;
        }))
    {
        choices.push_back({selected, QStringLiteral("Current"),
                           this->isOwned(category, selected)});
    }

    if (category == Category::Paint && !selected.isEmpty())
    {
        getApp()->getSeventvPaints()->loadPaintByID(selected);
    }
    else if (category == Category::Badge && !selected.isEmpty())
    {
        getApp()->getSeventvBadges()->loadBadgeByID(selected);
    }

    const auto preview =
        this->displayName_.isEmpty() ? this->login_ : this->displayName_;
    this->grid_->setChoices(std::move(choices), selected, preview, QColor());
    this->grid_->setFilter(this->search_->text());
}

void OvtvPage::populate(const OvtvProfile &profile)
{
    this->displayName_ = profile.displayName;
    this->paint_ = profile.paint;
    this->badge_ = profile.badge;
    this->twitch_ = profile.twitch;
    this->ffz_ = profile.ffz;
    this->chatterino_ = profile.chatterino;
    {
        const QSignalBlocker blocker(this->name_);
        this->name_->setText(profile.displayName);
    }
    this->dirty_ = false;
    this->updateActions();
    this->populateCategory(this->category_);
    Q_EMIT this->previewChanged();
}

OvtvProfile OvtvPage::selection() const
{
    OvtvProfile profile;
    profile.uid = this->uid_;
    profile.login = this->login_;
    profile.displayName = (this->admin_ || this->adminEditor_)
                              ? this->name_->text().trimmed()
                              : this->displayName_;
    profile.paint = this->paint_;
    profile.badge = this->badge_;
    profile.twitch = this->twitch_;
    profile.ffz = this->ffz_;
    profile.chatterino = this->chatterino_;
    return profile;
}

void OvtvPage::updateActions()
{
    this->admin_ = OvtvAdmin::instance()->isAdmin();
    const bool canEditName = this->admin_ || this->adminEditor_;
    this->name_->setEnabled(!this->busy_);
    this->name_->setReadOnly(!canEditName);
    this->name_->setToolTip(
        canEditName
            ? QStringLiteral("Administrators can change this display name.")
            : QStringLiteral(
                  "Only OVTV administrators can change display names."));
    const bool targetReady = !this->adminEditor_ || !this->login_.isEmpty();
    this->categoryTabs_->setEnabled(!this->busy_ && targetReady);
    this->search_->setEnabled(!this->busy_ && targetReady);
    this->grid_->setEnabled(!this->busy_ && targetReady);
    this->name_->setEnabled(!this->busy_ && targetReady);
    this->refresh_->setEnabled(!this->busy_);
    this->signIn_->setEnabled(!this->busy_ && this->key_.isEmpty());
    bool authorized = !this->busy_ && !this->key_.isEmpty();
    if (this->adminEditor_)
    {
        authorized = !this->busy_ && targetReady && this->admin_ &&
                     !OvtvAdmin::instance()->sessionKey().isEmpty();
    }
    this->publish_->setEnabled(authorized);
    this->reset_->setEnabled(authorized);
}

void OvtvPage::signIn()
{
    const auto account = getApp()->getAccounts()->twitch.getCurrent();
    auto token = account->getOAuthToken();
    if (token.startsWith(QStringLiteral("oauth:"), Qt::CaseInsensitive))
    {
        token.remove(0, 6);
    }
    if (account->getUserId() != this->uid_ || token.isEmpty())
    {
        this->status_->setText(
            QStringLiteral("Log in to Twitch and reopen Vanity."));
        return;
    }
    this->busy_ = true;
    this->updateActions();
    this->status_->setText(QStringLiteral("Signing in…"));
    NetworkRequest(QUrl(OVTV_API + QStringLiteral("session/token")),
                   NetworkRequestType::Post)
        .caller(this)
        .followRedirects(false)
        .json(QJsonObject{{QStringLiteral("accessToken"), token}})
        .hideRequestBody()
        .timeout(12000)
        .onSuccess([this](const NetworkResult &result) {
            const auto body = result.parseJson();
            const auto me = body[QStringLiteral("me")].toObject();
            if (me[QStringLiteral("uid")].toString() == this->uid_ &&
                me[QStringLiteral("login")].toString() == this->login_)
            {
                this->key_ = body[QStringLiteral("key")].toString();
                this->storeSession();
                OvtvAdmin::instance()->adoptSession(
                    this->key_, this->uid_,
                    me[QStringLiteral("admin")].toBool());
            }
            this->status_->setText(
                this->key_.isEmpty()
                    ? QStringLiteral("Could not verify your OVTV identity.")
                    : QStringLiteral(
                          "Connected as %1.")
                          .arg(this->login_));
        })
        .onError([this](const NetworkResult &result) {
            const auto detail =
                result.parseJson().value(QStringLiteral("error")).toString();
            QString message = QStringLiteral("Sign-in failed");
            if (!detail.isEmpty())
            {
                message += QStringLiteral(": ") + detail;
            }
            else if (result.status())
            {
                message += QStringLiteral(" (HTTP %1)").arg(*result.status());
            }
            else
            {
                message += QStringLiteral(": ") + result.formatError();
            }
            if (result.status() == 401)
            {
                message += QStringLiteral(
                    ". The OVTV API must validate Helix with your "
                    "desktop token's Client-ID (see OVTV.md).");
            }
            this->status_->setText(message);
        })
        .finally([this] {
            this->busy_ = false;
            this->updateActions();
        })
        .execute();
}

void OvtvPage::save(bool reset)
{
    if (this->adminEditor_)
    {
        if (!OvtvAdmin::instance()->isAdmin())
        {
            this->status_->setText(QStringLiteral(
                "Only OVTV administrators can make these changes."));
            return;
        }
        if (this->login_.isEmpty())
        {
            return;
        }
        if (reset &&
            QMessageBox::question(
                this, QStringLiteral("Reset OVTV profile"),
                QStringLiteral("Delete the OVTV profile for %1, including "
                               "its display name?")
                    .arg(this->login_)) != QMessageBox::Yes)
        {
            return;
        }
    }
    else if (getApp()->getAccounts()->twitch.getCurrent()->getUserId() !=
             this->uid_)
    {
        this->status_->setText(
            QStringLiteral("Your Twitch account changed. Reopen Vanity."));
        return;
    }
    this->busy_ = true;
    this->updateActions();
    this->status_->setText(reset ? QStringLiteral("Resetting…")
                                 : QStringLiteral("Publishing…"));
    const auto sessionKey =
        this->adminEditor_ ? OvtvAdmin::instance()->sessionKey() : this->key_;
    const auto targetLogin = this->login_;
    auto request =
        NetworkRequest(
            QUrl(OVTV_API + QStringLiteral("profiles/") + targetLogin),
            reset ? NetworkRequestType::Delete : NetworkRequestType::Put)
            .followRedirects(false)
            .header("Authorization", QStringLiteral("Bearer ") + sessionKey)
            .timeout(12000);
    if (!reset)
    {
        request = std::move(request).json(this->selection().cosmetics());
    }
    QPointer<OvtvPage> page(this);
    std::move(request)
        .onSuccess([page, reset, targetLogin](const NetworkResult &result) {
            if (!result.parseJson()[QStringLiteral("ok")].toBool())
            {
                if (page)
                {
                    page->status_->setText(
                        QStringLiteral("OVTV did not confirm the change."));
                }
                return;
            }
            OvtvCosmetics::instance()->refresh();
            if (page)
            {
                page->dirty_ = false;
                if (reset)
                {
                    OvtvProfile cleared;
                    if (!page->admin_)
                    {
                        cleared.displayName = page->displayName_;
                    }
                    page->populate(cleared);
                }
                if (page->adminEditor_)
                {
                    page->status_->setText(
                        reset
                            ? QStringLiteral("Removed the OVTV profile for %1.")
                                  .arg(targetLogin)
                            : QStringLiteral("Saved OVTV changes for %1.")
                                  .arg(targetLogin));
                }
                else
                {
                    page->status_->setText(
                        reset ? QStringLiteral("OVTV look removed.")
                              : QStringLiteral("OVTV look published."));
                }
            }
        })
        .onError([page](const NetworkResult &result) {
            if (!page)
            {
                return;
            }
            if (result.status() == 401)
            {
                if (page->adminEditor_)
                {
                    OvtvAdmin::instance()->clearSession();
                    OvtvAdmin::instance()->refresh();
                    page->status_->setText(QStringLiteral(
                        "The OVTV session expired. Signing in again…"));
                    return;
                }
                page->key_.clear();
                page->storeSession();
                page->status_->setText(
                    QStringLiteral("Session expired. Sign in again."));
            }
            else
            {
                page->status_->setText(QStringLiteral("Could not save: ") +
                                       result.formatError());
            }
        })
        .finally([page] {
            if (page)
            {
                page->busy_ = false;
                page->updateActions();
            }
        })
        .execute();
}

}  // namespace chatterino
