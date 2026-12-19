#pragma once

#include <QWidget>

class QCloseEvent;

namespace chatterino {

class StreamPreviewWidget;

class StreamPreviewWindow : public QWidget
{
    Q_OBJECT

public:
    static void open(const QString &channelLogin);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    explicit StreamPreviewWindow(QString channelLogin);

    StreamPreviewWidget *preview_{};
};

}  // namespace chatterino
