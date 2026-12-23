#include "widgets/dialogs/StreamPreviewWidget.hpp"

#include "singletons/Settings.hpp"
#include "util/StreamLink.hpp"

#if defined(Q_OS_MACOS)
#    include "widgets/dialogs/StreamPreviewMac.hpp"
#endif

#include <QEvent>
#include <QHideEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QMoveEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QShowEvent>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

#if defined(MOLTORINO_HAS_WEBVIEW2) || defined(Q_OS_MACOS)
#    define MOLTORINO_HAS_PREVIEW_WEBVIEW 1
#endif

#ifdef MOLTORINO_HAS_WEBVIEW2
#    include <windows.h>
#    include <unknwn.h>
#    ifndef interface
#        define interface struct
#        define MOLTORINO_DEFINED_INTERFACE
#    endif
#    include <WebView2.h>
#    ifdef MOLTORINO_DEFINED_INTERFACE
#        undef interface
#        undef MOLTORINO_DEFINED_INTERFACE
#    endif
#    include <wrl.h>

#    include <string>
#endif

#ifdef MOLTORINO_HAS_PREVIEW_WEBVIEW
#    include <QDir>
#    include <QFile>
#    include <QHostAddress>
#    include <QNetworkProxy>
#    include <QPointer>
#    include <QProcess>
#    include <QTcpServer>
#    include <QTcpSocket>
#    include <QTemporaryDir>
#endif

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

#ifdef MOLTORINO_HAS_WEBVIEW2
HRESULT copyWebViewString(const wchar_t *source, LPWSTR *value)
{
    if (value == nullptr)
    {
        return E_POINTER;
    }
    const auto length = source == nullptr ? 0 : wcslen(source);
    auto *copy = static_cast<LPWSTR>(
        CoTaskMemAlloc((length + 1) * sizeof(wchar_t)));
    if (copy == nullptr)
    {
        return E_OUTOFMEMORY;
    }
    if (length > 0)
    {
        memcpy(copy, source, length * sizeof(wchar_t));
    }
    copy[length] = L'\0';
    *value = copy;
    return S_OK;
}

class PreviewEnvironmentOptions final
    : public Microsoft::WRL::RuntimeClass<
          Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
          ICoreWebView2EnvironmentOptions>
{
public:
    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(
        LPWSTR *value) override
    {
        return copyWebViewString(this->arguments_.c_str(), value);
    }

    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(
        LPCWSTR value) override
    {
        this->arguments_ = value == nullptr ? L"" : value;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_Language(LPWSTR *value) override
    {
        return copyWebViewString(this->language_.c_str(), value);
    }

    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR value) override
    {
        this->language_ = value == nullptr ? L"" : value;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(
        LPWSTR *value) override
    {
        return copyWebViewString(L"152.0.4191.47", value);
    }

    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(
        LPCWSTR) override
    {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(
        BOOL *allow) override
    {
        if (allow == nullptr)
        {
            return E_POINTER;
        }
        *allow = FALSE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(
        BOOL) override
    {
        return S_OK;
    }

private:
    std::wstring arguments_;
    std::wstring language_;
};
#endif

#ifdef MOLTORINO_HAS_PREVIEW_WEBVIEW
QString mpegtsPreviewPage()
{
    return QStringLiteral(
        R"(<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<script src="/mpegts.min.js"></script>
<style>
html, body { margin: 0; height: 100%; background: #000; overflow: hidden; }
video { width: 100%; height: 100%; object-fit: contain; background: #000; }
.status {
  color: #f6eeee; font: 13px/1.4 Gabarito, Segoe UI, sans-serif;
  display: grid; place-items: center; height: 100%; padding: 16px; text-align: center;
}
</style>
</head>
<body>
<video id="player" autoplay playsinline controls muted></video>
<script>
const video = document.getElementById('player');
function fail(message) {
  document.body.innerHTML = '<div class="status"></div>';
  document.querySelector('.status').textContent = message;
}
if (!(window.mpegts && mpegts.getFeatureList && mpegts.getFeatureList().mseLivePlayback)) {
  fail('MPEG-TS playback is not supported in this WebView.');
} else {
  const player = mpegts.createPlayer({
    type: 'mpegts',
    isLive: true,
    url: '/live'
  }, {
    enableWorker: false,
    enableStashBuffer: true,
    stashInitialSize: 384,
    liveBufferLatencyChasing: true
  });
  player.attachMediaElement(video);
  player.load();
  const start = () => player.play().then(() => {
    video.muted = false;
  }).catch(() => {
    video.muted = true;
    player.play().catch(() => {});
  });
  start();
  player.on(mpegts.Events.ERROR, () => {
    fail('Stream playback failed. Try refreshing the preview.');
  });
}
</script>
</body>
</html>)");
}

bool writePreviewPlayerFiles(const QString &hostDir)
{
    QFile scriptSource(QStringLiteral(":/preview-player/mpegts.min.js"));
    QFile scriptDest(QDir(hostDir).filePath(QStringLiteral("mpegts.min.js")));
    if (!scriptSource.open(QIODevice::ReadOnly) ||
        !scriptDest.open(QIODevice::WriteOnly) ||
        scriptDest.write(scriptSource.readAll()) < 0)
    {
        return false;
    }
    scriptDest.close();

    QFile page(QDir(hostDir).filePath(QStringLiteral("index.html")));
    if (!page.open(QIODevice::WriteOnly) ||
        page.write(mpegtsPreviewPage().toUtf8()) < 0)
    {
        return false;
    }
    return true;
}

QString twitchEmbedPlayerUrl(const QString &channelLogin)
{
    // Load the official player as a top-level document so injected ad scripts
    // can run in the same origin (iframe embeds are cross-origin and blocked).
    return QStringLiteral(
               "https://player.twitch.tv/?channel=%1&parent=player.twitch.tv"
               "&autoplay=true&muted=false")
        .arg(channelLogin);
}

QString loadTwitchAdScript()
{
    QFile file(QStringLiteral(":/preview-player/video-swap-new.user.js"));
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    // Marker first so we can confirm injection ran in the page context.
    return QStringLiteral(
               "window.__moltorinoTwitchAdblock='video-swap-new';\n") +
           QString::fromUtf8(file.readAll());
}

// Serves the player page and proxies Streamlink's one-shot HTTP stream on the
// same http://127.0.0.1 origin. A separate HTTPS virtual host cannot read that
// loopback stream.
class PreviewRelay : public QObject
{
public:
    bool start(quint16 streamPort, const QString &hostDir)
    {
        this->streamPort_ = streamPort;
        QFile page(QDir(hostDir).filePath(QStringLiteral("index.html")));
        QFile script(QDir(hostDir).filePath(QStringLiteral("mpegts.min.js")));
        if (!page.open(QIODevice::ReadOnly) || !script.open(QIODevice::ReadOnly))
        {
            return false;
        }
        this->page_ = page.readAll();
        this->script_ = script.readAll();
        if (this->page_.isEmpty() || this->script_.isEmpty() ||
            !this->server_.listen(QHostAddress::LocalHost, 0))
        {
            return false;
        }
        QObject::connect(&this->server_, &QTcpServer::newConnection, this, [this] {
            while (auto *client = this->server_.nextPendingConnection())
            {
                client->setParent(this);
                client->setProxy(QNetworkProxy::NoProxy);
                auto *state = new QByteArray;
                QObject::connect(client, &QTcpSocket::readyRead, this,
                                 [this, client, state] {
                                     this->onClient(client, state);
                                 });
                QObject::connect(client, &QTcpSocket::disconnected, client,
                                 [state] {
                                     delete state;
                                 });
                if (client->bytesAvailable() > 0)
                {
                    this->onClient(client, state);
                }
            }
        });
        return true;
    }

    QString pageUrl() const
    {
        return QStringLiteral("http://127.0.0.1:%1/index.html")
            .arg(this->server_.serverPort());
    }

private:
    struct LiveState : QObject
    {
        explicit LiveState(QObject *parent)
            : QObject(parent)
        {
        }
        QByteArray pending;
        bool headersDone = false;
    };

    void onClient(QTcpSocket *client, QByteArray *state)
    {
        if (client->property("handled").toBool())
        {
            return;
        }
        state->append(client->readAll());
        if (!state->contains("\r\n\r\n"))
        {
            return;
        }
        client->setProperty("handled", true);
        const auto lineEnd = state->indexOf("\r\n");
        auto path = QString::fromLatin1(state->left(lineEnd)).section(' ', 1, 1);
        const auto query = path.indexOf('?');
        if (query >= 0)
        {
            path.truncate(query);
        }
        if (path == QLatin1String("/live"))
        {
            this->proxyLive(client);
            return;
        }

        const QByteArray *body = nullptr;
        const char *type = "text/plain";
        if (path == QLatin1String("/") || path == QLatin1String("/index.html"))
        {
            body = &this->page_;
            type = "text/html; charset=utf-8";
        }
        else if (path == QLatin1String("/mpegts.min.js"))
        {
            body = &this->script_;
            type = "text/javascript; charset=utf-8";
        }
        if (body == nullptr)
        {
            client->write(
                "HTTP/1.1 404 Not Found\r\nConnection: close\r\n"
                "Content-Length: 0\r\n\r\n");
            client->disconnectFromHost();
            return;
        }
        QByteArray header = "HTTP/1.1 200 OK\r\nConnection: close\r\n"
                            "Cache-Control: no-store\r\nContent-Type: ";
        header += type;
        header += "\r\nContent-Length: ";
        header += QByteArray::number(body->size());
        header += "\r\n\r\n";
        client->write(header);
        client->write(*body);
        client->disconnectFromHost();
    }

    void proxyLive(QTcpSocket *client)
    {
        auto *upstream = new QTcpSocket(client);
        upstream->setProxy(QNetworkProxy::NoProxy);
        auto *live = new LiveState(upstream);
        QObject::connect(upstream, &QTcpSocket::connected, upstream, [upstream] {
            upstream->write(
                "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
        });
        QObject::connect(
            upstream, &QTcpSocket::readyRead, this, [client, upstream, live] {
                live->pending.append(upstream->readAll());
                if (!live->headersDone)
                {
                    const auto split = live->pending.indexOf("\r\n\r\n");
                    if (split < 0)
                    {
                        return;
                    }
                    const auto body = live->pending.mid(split + 4);
                    live->headersDone = true;
                    live->pending.clear();
                    client->write(
                        "HTTP/1.1 200 OK\r\nContent-Type: video/mp2t\r\n"
                        "Cache-Control: no-store\r\nConnection: close\r\n\r\n");
                    if (!body.isEmpty())
                    {
                        client->write(body);
                    }
                    return;
                }
                client->write(live->pending);
                live->pending.clear();
            });
        QObject::connect(upstream, &QTcpSocket::disconnected, client,
                         [client] {
                             client->disconnectFromHost();
                         });
        QObject::connect(client, &QTcpSocket::disconnected, upstream,
                         [upstream] {
                             upstream->abort();
                         });
        upstream->connectToHost(QHostAddress::LocalHost, this->streamPort_);
    }

    QTcpServer server_;
    quint16 streamPort_ = 0;
    QByteArray page_;
    QByteArray script_;
};
#endif

}  // namespace

class StreamPreviewWidget::ResizeHandle : public QWidget
{
public:
    explicit ResizeHandle(StreamPreviewWidget *preview)
        : QWidget(preview)
        , preview_(preview)
    {
        this->setFixedHeight(6);
        this->setCursor(Qt::SizeVerCursor);
        this->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        this->setToolTip(QStringLiteral("Drag to resize preview"));
    }

protected:
    void paintEvent(QPaintEvent * /*event*/) override
    {
        QPainter painter(this);
        painter.fillRect(this->rect(), QColor(20, 8, 10));
        painter.setPen(QPen(QColor(204, 31, 48, 160), 1));
        const auto midY = this->height() / 2;
        const auto left = this->width() / 2 - 14;
        painter.drawLine(left, midY, left + 28, midY);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }
        this->dragging_ = true;
        this->dragStartY_ = event->globalPosition().y();
        this->dragStartHeight_ = this->preview_->previewHeight();
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!this->dragging_)
        {
            return;
        }
        const auto delta =
            static_cast<int>(event->globalPosition().y() - this->dragStartY_);
        this->preview_->setPreviewHeight(this->dragStartHeight_ + delta);
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            this->dragging_ = false;
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

private:
    StreamPreviewWidget *preview_{};
    bool dragging_ = false;
    qreal dragStartY_ = 0;
    int dragStartHeight_ = 0;
};

#ifdef MOLTORINO_HAS_PREVIEW_WEBVIEW
struct StreamPreviewWidget::Playback {
    QTemporaryDir hostDirectory;
    QProcess *streamlinkProcess = nullptr;
    PreviewRelay *relay = nullptr;
    QString pageUrl;
    bool useVirtualHost = false;
    bool injectTwitchAdScript = false;
#    ifdef MOLTORINO_HAS_WEBVIEW2
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller;
    Microsoft::WRL::ComPtr<ICoreWebView2> webView;
#    elif defined(Q_OS_MACOS)
    void *macPreview = nullptr;
#    endif
};
#else
struct StreamPreviewWidget::Playback {
};
#endif

StreamPreviewWidget::StreamPreviewWidget(QWidget *parent)
    : QWidget(parent)
{
    this->setAttribute(Qt::WA_NativeWindow);
    this->setAttribute(Qt::WA_DontCreateNativeAncestors);
    this->setAutoFillBackground(true);

    this->surface_ = new QWidget(this);
    this->surface_->setAttribute(Qt::WA_NativeWindow);
    this->surface_->setAttribute(Qt::WA_DontCreateNativeAncestors);
    this->status_ = new QLabel(QStringLiteral("Opening the live preview…"), this);
    this->status_->setAlignment(Qt::AlignCenter);
    this->status_->setWordWrap(true);
    this->resizeHandle_ = new ResizeHandle(this);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(this->status_);
    layout->addWidget(this->surface_, 1);
    layout->addWidget(this->resizeHandle_);
    this->status_->hide();
}

StreamPreviewWidget::~StreamPreviewWidget()
{
    this->detachGeometryWatchers();
    this->closePlayback();
}

void StreamPreviewWidget::setChannelLogin(const QString &channelLogin)
{
    const auto login = safeChannelLogin(channelLogin);
    if (login == this->channelLogin_)
    {
        return;
    }
    const auto wasPlaying = this->isPlaying();
    this->stop();
    this->channelLogin_ = login;
    if (wasPlaying && !this->channelLogin_.isEmpty())
    {
        this->start();
    }
}

QString StreamPreviewWidget::channelLogin() const
{
    return this->channelLogin_;
}

bool StreamPreviewWidget::isPlaying() const
{
    return this->playbackStarted_;
}

void StreamPreviewWidget::start()
{
    if (this->channelLogin_.isEmpty())
    {
        return;
    }
    this->show();
    this->surface_->winId();
    this->attachGeometryWatchers();
    this->startPlayback();
    this->scheduleGeometrySync();
}

void StreamPreviewWidget::stop()
{
    ++this->resolveGeneration_;
    this->detachGeometryWatchers();
    this->closePlayback();
    this->playbackStarted_ = false;
    this->status_->hide();
}

void StreamPreviewWidget::syncGeometry()
{
    this->resizePlayback();
}

int StreamPreviewWidget::clampPreviewHeight(int height) const
{
    auto maxHeight = MAX_HEIGHT;
    if (auto *parent = this->parentWidget())
    {
        maxHeight = std::min(maxHeight, std::max(MIN_HEIGHT, parent->height() - 120));
    }
    return std::clamp(height, MIN_HEIGHT, maxHeight);
}

void StreamPreviewWidget::setResizeHandleVisible(bool visible)
{
    if (this->resizeHandle_ != nullptr)
    {
        this->resizeHandle_->setVisible(visible);
    }
}

void StreamPreviewWidget::setPreviewHeight(int height)
{
    const auto clamped = this->clampPreviewHeight(height);
    if (this->height() == clamped && this->minimumHeight() == clamped &&
        this->maximumHeight() == clamped)
    {
        return;
    }
    this->setFixedHeight(clamped);
    this->syncGeometry();
    Q_EMIT this->heightChanged(clamped);
}

int StreamPreviewWidget::previewHeight() const
{
    return std::max(this->height(), MIN_HEIGHT);
}

void StreamPreviewWidget::showStatus(const QString &text)
{
    this->status_->setText(text);
    this->status_->show();
}

void StreamPreviewWidget::resizePlayback()
{
#ifdef MOLTORINO_HAS_WEBVIEW2
    if (this->playback_ == nullptr || !this->playback_->controller ||
        this->surface_ == nullptr)
    {
        return;
    }
    RECT bounds{};
    GetClientRect(reinterpret_cast<HWND>(this->surface_->winId()), &bounds);
    if (bounds.right <= bounds.left || bounds.bottom <= bounds.top)
    {
        return;
    }
    this->playback_->controller->put_Bounds(bounds);
    this->playback_->controller->NotifyParentWindowPositionChanged();
#elif defined(Q_OS_MACOS)
    if (this->playback_ == nullptr || this->playback_->macPreview == nullptr ||
        this->surface_ == nullptr)
    {
        return;
    }
    resizeMacStreamPreview(this->playback_->macPreview, this->surface_);
#else
    Q_UNUSED(this);
#endif
}

void StreamPreviewWidget::scheduleGeometrySync()
{
    if (this->geometrySyncQueued_)
    {
        return;
    }
    this->geometrySyncQueued_ = true;
    QTimer::singleShot(0, this, [this] {
        this->geometrySyncQueued_ = false;
        this->resizePlayback();
    });
}

void StreamPreviewWidget::attachGeometryWatchers()
{
    this->detachGeometryWatchers();
    for (QWidget *widget = this; widget != nullptr;
         widget = widget->parentWidget())
    {
        widget->installEventFilter(this);
        this->geometryWatchers_.emplace_back(widget);
    }
}

void StreamPreviewWidget::detachGeometryWatchers()
{
    for (const auto &watcher : this->geometryWatchers_)
    {
        if (watcher)
        {
            watcher->removeEventFilter(this);
        }
    }
    this->geometryWatchers_.clear();
}

void StreamPreviewWidget::closePlayback()
{
#ifdef MOLTORINO_HAS_PREVIEW_WEBVIEW
    if (this->playback_ != nullptr)
    {
        delete this->playback_->relay;
        this->playback_->relay = nullptr;
        if (this->playback_->streamlinkProcess != nullptr)
        {
            this->playback_->streamlinkProcess->kill();
            this->playback_->streamlinkProcess->waitForFinished(3000);
            delete this->playback_->streamlinkProcess;
            this->playback_->streamlinkProcess = nullptr;
        }
#    ifdef MOLTORINO_HAS_WEBVIEW2
        if (this->playback_->controller)
        {
            this->playback_->controller->Close();
            this->playback_->controller.Reset();
            this->playback_->webView.Reset();
        }
#    elif defined(Q_OS_MACOS)
        if (this->playback_->macPreview != nullptr)
        {
            closeMacStreamPreview(this->playback_->macPreview);
            this->playback_->macPreview = nullptr;
        }
#    endif
    }
    delete this->playback_;
    this->playback_ = nullptr;
#    ifdef MOLTORINO_HAS_WEBVIEW2
    if (this->comInitialized_)
    {
        CoUninitialize();
        this->comInitialized_ = false;
    }
#    endif
#endif
}

void StreamPreviewWidget::startPlayback()
{
    if (this->playbackStarted_ || this->channelLogin_.isEmpty())
    {
        return;
    }
    this->playbackStarted_ = true;
    const auto generation = ++this->resolveGeneration_;

#ifndef MOLTORINO_HAS_PREVIEW_WEBVIEW
    this->showStatus(QStringLiteral(
        "Live preview is not available on this platform."));
    return;
#else
    const auto player = getSettings()->previewPlayer.getValue().trimmed().toLower();
    if (player != QStringLiteral("streamlink"))
    {
        this->showStatus(QStringLiteral("Opening Twitch preview…"));
        this->openEmbedPlayer();
        return;
    }

    this->showStatus(QStringLiteral("Opening Streamlink preview…"));

    QPointer<StreamPreviewWidget> self(this);
    startStreamlinkHttpPreview(
        this->channelLogin_,
        [self, generation](QProcess *process, QString localUrl, QString error) {
            if (!self || generation != self->resolveGeneration_ ||
                !self->playbackStarted_)
            {
                if (process != nullptr)
                {
                    process->kill();
                    process->deleteLater();
                }
                return;
            }
            if (process == nullptr || localUrl.isEmpty())
            {
                self->showStatus(
                    error.isEmpty()
                        ? QStringLiteral(
                              "Streamlink could not start a local preview stream.")
                        : error);
                return;
            }
            self->status_->hide();
            self->openStreamPlayer(process, localUrl);
        });
#endif
}

void StreamPreviewWidget::openStreamPlayer(QProcess *streamlinkProcess,
                                           const QString &localUrl)
{
#ifndef MOLTORINO_HAS_PREVIEW_WEBVIEW
    Q_UNUSED(streamlinkProcess);
    Q_UNUSED(localUrl);
#else
    if (streamlinkProcess == nullptr || localUrl.isEmpty())
    {
        if (streamlinkProcess != nullptr)
        {
            streamlinkProcess->kill();
            streamlinkProcess->deleteLater();
        }
        this->showStatus(QStringLiteral("Live preview could not start."));
        return;
    }

    if (this->playback_ != nullptr)
    {
        this->closePlayback();
        this->playbackStarted_ = true;
    }

#    ifdef MOLTORINO_HAS_WEBVIEW2
    const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    this->comInitialized_ = com == S_OK;
    if (FAILED(com))
    {
        streamlinkProcess->kill();
        streamlinkProcess->deleteLater();
        this->showStatus(QStringLiteral("Live preview could not start."));
        return;
    }
#    endif

    const auto streamPort = QUrl(localUrl).port();
    this->playback_ = new Playback;
    this->playback_->streamlinkProcess = streamlinkProcess;
    if (streamPort <= 0 || !this->playback_->hostDirectory.isValid() ||
        !writePreviewPlayerFiles(this->playback_->hostDirectory.path()))
    {
        this->showStatus(QStringLiteral("Live preview could not start."));
        return;
    }
    this->playback_->relay = new PreviewRelay;
    if (!this->playback_->relay->start(
            static_cast<quint16>(streamPort),
            this->playback_->hostDirectory.path()))
    {
        this->showStatus(QStringLiteral("Live preview could not start."));
        return;
    }
    this->playback_->pageUrl = this->playback_->relay->pageUrl();
    this->showWebView();
#endif
}

void StreamPreviewWidget::openEmbedPlayer()
{
#ifndef MOLTORINO_HAS_PREVIEW_WEBVIEW
    this->showStatus(QStringLiteral(
        "Live preview is not available on this platform."));
#else
    if (this->playback_ != nullptr)
    {
        this->closePlayback();
        this->playbackStarted_ = true;
    }

#    ifdef MOLTORINO_HAS_WEBVIEW2
    const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    this->comInitialized_ = com == S_OK;
    if (FAILED(com))
    {
        this->showStatus(QStringLiteral("Live preview could not start."));
        return;
    }
#    endif

    this->playback_ = new Playback;
    if (!this->playback_->hostDirectory.isValid())
    {
        this->showStatus(QStringLiteral("Live preview could not start."));
        return;
    }
    this->playback_->injectTwitchAdScript = true;
    this->playback_->pageUrl = twitchEmbedPlayerUrl(this->channelLogin_);
    this->showWebView();
#endif
}

void StreamPreviewWidget::showWebView()
{
#ifndef MOLTORINO_HAS_PREVIEW_WEBVIEW
    this->showStatus(QStringLiteral(
        "Live preview is not available on this platform."));
#elif defined(Q_OS_MACOS)
    if (this->playback_ == nullptr)
    {
        this->showStatus(QStringLiteral("Live preview could not start."));
        return;
    }

    QPointer<StreamPreviewWidget> self(this);
    const auto script = this->playback_->injectTwitchAdScript
                            ? loadTwitchAdScript()
                            : QString();
    this->playback_->macPreview = createMacStreamPreview(
        this->surface_, script, [self](const QString &error) {
            if (self)
            {
                self->showStatus(error);
            }
        });
    if (this->playback_->macPreview == nullptr)
    {
        this->showStatus(QStringLiteral("Live preview could not open."));
        return;
    }
    this->status_->hide();
    this->resizePlayback();
    navigateMacStreamPreview(this->playback_->macPreview,
                             this->playback_->pageUrl);
#else
    if (this->playback_ == nullptr)
    {
        this->showStatus(QStringLiteral("Live preview could not start."));
        return;
    }

    auto options = Microsoft::WRL::Make<PreviewEnvironmentOptions>();
    if (options)
    {
        options->put_AdditionalBrowserArguments(
            L"--autoplay-policy=no-user-gesture-required");
    }
    const auto userData =
        this->playback_->hostDirectory.filePath(QStringLiteral("profile"));
    QDir().mkpath(userData);

    QPointer<StreamPreviewWidget> self(this);
    const auto created = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, reinterpret_cast<LPCWSTR>(userData.utf16()), options.Get(),
        Microsoft::WRL::Callback<
            ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [self](HRESULT result,
                   ICoreWebView2Environment *environment) -> HRESULT {
                if (!self)
                {
                    return S_OK;
                }
                if (FAILED(result) || environment == nullptr)
                {
                    self->showStatus(QStringLiteral(
                        "Install Microsoft Edge WebView2 to watch previews."));
                    return S_OK;
                }
                environment->CreateCoreWebView2Controller(
                    reinterpret_cast<HWND>(self->surface_->winId()),
                    Microsoft::WRL::Callback<
                        ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [self](HRESULT result,
                               ICoreWebView2Controller *controller) -> HRESULT {
                            if (!self)
                            {
                                if (controller != nullptr)
                                {
                                    controller->Close();
                                }
                                return S_OK;
                            }
                            if (FAILED(result) || controller == nullptr ||
                                self->playback_ == nullptr)
                            {
                                self->showStatus(QStringLiteral(
                                    "Live preview could not open."));
                                return S_OK;
                            }
                            self->playback_->controller = controller;
                            controller->get_CoreWebView2(
                                &self->playback_->webView);
                            if (!self->playback_->webView)
                            {
                                self->showStatus(QStringLiteral(
                                    "Live preview could not open."));
                                return S_OK;
                            }
                            if (self->playback_->useVirtualHost)
                            {
                                Microsoft::WRL::ComPtr<ICoreWebView2_3> webView3;
                                if (SUCCEEDED(self->playback_->webView.As(
                                        &webView3)))
                                {
                                    const auto host =
                                        self->playback_->hostDirectory.path();
                                    webView3->SetVirtualHostNameToFolderMapping(
                                        L"preview.chatterino.local",
                                        reinterpret_cast<LPCWSTR>(host.utf16()),
                                        COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
                                }
                            }
                            controller->put_IsVisible(TRUE);
                            self->status_->hide();
                            self->resizePlayback();
                            const auto pageUrl = self->playback_->pageUrl;
                            const auto navigate = [self, pageUrl] {
                                if (!self || self->playback_ == nullptr ||
                                    !self->playback_->webView)
                                {
                                    return;
                                }
                                self->playback_->webView->Navigate(
                                    reinterpret_cast<LPCWSTR>(
                                        pageUrl.utf16()));
                            };
                            const auto injectThenNavigate = [self, navigate] {
                                if (!self || self->playback_ == nullptr ||
                                    !self->playback_->webView ||
                                    !self->playback_->injectTwitchAdScript)
                                {
                                    navigate();
                                    return;
                                }
                                // Keep the QString alive for the sync COM copy.
                                const auto script = loadTwitchAdScript();
                                if (script.isEmpty())
                                {
                                    navigate();
                                    return;
                                }
                                if (FAILED(
                                        self->playback_->webView
                                            ->AddScriptToExecuteOnDocumentCreated(
                                                reinterpret_cast<LPCWSTR>(
                                                    script.utf16()),
                                                Microsoft::WRL::Callback<
                                                    ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
                                                    [navigate](HRESULT result,
                                                               LPCWSTR)
                                                        -> HRESULT {
                                                        Q_UNUSED(result);
                                                        navigate();
                                                        return S_OK;
                                                    })
                                                    .Get())))
                                {
                                    navigate();
                                }
                            };
                            if (self->playback_->injectTwitchAdScript)
                            {
                                // TwitchAdSolutions uses eval()/blob Workers;
                                // Twitch CSP blocks those unless bypassed
                                // (extensions do this automatically).
                                auto *webView = self->playback_->webView.Get();
                                webView->CallDevToolsProtocolMethod(
                                    L"Page.enable", L"{}",
                                    Microsoft::WRL::Callback<
                                        ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                                        [webView, injectThenNavigate](
                                            HRESULT, LPCWSTR) -> HRESULT {
                                            webView->CallDevToolsProtocolMethod(
                                                L"Page.setBypassCSP",
                                                L"{\"enabled\":true}",
                                                Microsoft::WRL::Callback<
                                                    ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                                                    [injectThenNavigate](
                                                        HRESULT,
                                                        LPCWSTR) -> HRESULT {
                                                        injectThenNavigate();
                                                        return S_OK;
                                                    })
                                                    .Get());
                                            return S_OK;
                                        })
                                        .Get());
                                return S_OK;
                            }
                            navigate();
                            return S_OK;
                        })
                        .Get());
                return S_OK;
            })
            .Get());
    if (FAILED(created))
    {
        this->showStatus(QStringLiteral(
            "Install Microsoft Edge WebView2 to watch previews."));
    }
#endif
}

void StreamPreviewWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    this->scheduleGeometrySync();
}

void StreamPreviewWidget::moveEvent(QMoveEvent *event)
{
    QWidget::moveEvent(event);
    this->scheduleGeometrySync();
}

void StreamPreviewWidget::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
}

bool StreamPreviewWidget::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type())
    {
        case QEvent::Move:
        case QEvent::Resize:
        case QEvent::LayoutRequest:
        case QEvent::Show:
        case QEvent::WindowStateChange:
        case QEvent::ScreenChangeInternal:
            this->scheduleGeometrySync();
            break;
        default:
            break;
    }
    return QWidget::eventFilter(watched, event);
}

bool StreamPreviewWidget::nativeEvent(const QByteArray &eventType,
                                      void *message, qintptr *result)
{
#ifdef MOLTORINO_HAS_WEBVIEW2
    const auto *msg = static_cast<const MSG *>(message);
    if (msg != nullptr &&
        (msg->message == WM_MOVE || msg->message == WM_SIZE ||
         msg->message == WM_WINDOWPOSCHANGED) &&
        this->playback_ != nullptr && this->playback_->controller)
    {
        this->scheduleGeometrySync();
    }
#else
    Q_UNUSED(message);
#endif
    return QWidget::nativeEvent(eventType, message, result);
}

void StreamPreviewWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    this->surface_->winId();
    this->attachGeometryWatchers();
    if (!this->channelLogin_.isEmpty() && !this->playbackStarted_)
    {
        this->startPlayback();
    }
    this->scheduleGeometrySync();
}

}  // namespace chatterino
