#include "widgets/dialogs/StreamPreviewWindow.hpp"

#include "widgets/dialogs/StreamPreviewWidget.hpp"

#include <QCloseEvent>
#include <QVBoxLayout>

namespace chatterino {
namespace {

QString safeChannelLogin(QString login)
{
    login = login.trimmed().toLower();
    for (const auto character : login)
    {
        const bool ok = character.isLetterOrNumber() || character == u'_';
        if (!ok)
        {
            return {};
        }
    }
    return login.size() <= 25 ? login : QString{};
}

}  // namespace

void StreamPreviewWindow::open(const QString &channelLogin)
{
    const auto login = safeChannelLogin(channelLogin);
    if (login.isEmpty())
    {
        return;
    }
    auto *window = new StreamPreviewWindow(login);
    window->show();
    window->raise();
    window->activateWindow();
}

StreamPreviewWindow::StreamPreviewWindow(QString channelLogin)
    : QWidget(nullptr)
{
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowFlag(Qt::Window);
    this->setWindowTitle(QStringLiteral("Preview — %1").arg(channelLogin));
    this->resize(960, 540);
    this->setMinimumSize(480, 270);

    this->preview_ = new StreamPreviewWidget(this);
    this->preview_->setChannelLogin(channelLogin);
    // Window chrome already handles resizing; hide the drag strip.
    this->preview_->setResizeHandleVisible(false);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(this->preview_);

    this->preview_->start();
}

void StreamPreviewWindow::closeEvent(QCloseEvent *event)
{
    if (this->preview_ != nullptr)
    {
        this->preview_->stop();
    }
    QWidget::closeEvent(event);
}

}  // namespace chatterino
