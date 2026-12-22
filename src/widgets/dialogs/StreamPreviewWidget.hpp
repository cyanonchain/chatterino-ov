#pragma once

#include <QPointer>
#include <QWidget>

#include <vector>

class QHideEvent;
class QLabel;
class QMouseEvent;
class QMoveEvent;
class QPaintEvent;
class QProcess;
class QResizeEvent;
class QShowEvent;

namespace chatterino {

class StreamPreviewWidget : public QWidget
{
    Q_OBJECT

public:
    static constexpr int MIN_HEIGHT = 120;
    static constexpr int MAX_HEIGHT = 640;

    explicit StreamPreviewWidget(QWidget *parent = nullptr);
    ~StreamPreviewWidget() override;

    void setChannelLogin(const QString &channelLogin);
    QString channelLogin() const;
    bool isPlaying() const;

    void start();
    void stop();
    void syncGeometry();
    void setPreviewHeight(int height);
    int previewHeight() const;
    void setResizeHandleVisible(bool visible);

Q_SIGNALS:
    void heightChanged(int height);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message,
                     qintptr *result) override;

private:
    class ResizeHandle;

    void startPlayback();
    void openEmbedPlayer();
    void openStreamPlayer(QProcess *streamlinkProcess, const QString &localUrl);
    void showWebView();
    void resizePlayback();
    void scheduleGeometrySync();
    void attachGeometryWatchers();
    void detachGeometryWatchers();
    void showStatus(const QString &text);
    void closePlayback();
    int clampPreviewHeight(int height) const;
    int resolveGeneration_ = 0;

    QString channelLogin_;
    QWidget *surface_{};
    QLabel *status_{};
    ResizeHandle *resizeHandle_{};
    bool playbackStarted_ = false;
    bool comInitialized_ = false;
    bool geometrySyncQueued_ = false;
    std::vector<QPointer<QObject>> geometryWatchers_;

    struct Playback;
    Playback *playback_ = nullptr;
};

}  // namespace chatterino
